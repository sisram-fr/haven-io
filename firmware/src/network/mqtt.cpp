// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): fork names taken from user_config.h, old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: configurable "havenio/..." topics and "havenio_..." IDs (user_config.h), renaming, removal of the original project's services and stability fixes.
// Modified by sqidram (2026) for Haven-io (audit): bounded command payload on the heap; unreachable JSON console fallback removed; blind key no longer in the discovery.
// Modified by sqidram (2026) for Haven-io (audit): settings under a lock; the client is reconfigured and connected only by the MQTT task.
// Modified by sqidram (2026) for Haven-io (audit, quality): one parser for the blind topics (parseBlindTopic, descriptionOf), never-subscribed absolute/set topic removed.
// Modified by sqidram (2026) for Haven-io (audit, architecture): messages through the log API.
// Modified by sqidram (2026) for Haven-io: Wi-Fi RSSI discovery declares its dBm unit; unknown "native_value" key removed.
// Modified by sqidram (2026) for Haven-io: blind class and room, full gateway device card (board, link, MAC), Remove button disabled by default, physical remotes as devices with an event entity.
// Modified by sqidram (2026) for Haven-io: entities named without the device name (no doubled names), config/diagnostic categories, state_class on the measurements, short state for the frame sensor.
// Modified by sqidram (2026) for Haven-io: firmware "update" entity (replaces the latest version sensor and the update binary sensor).
// Modified by sqidram (2026) for Haven-io: availability on every entity, everything published again when Home Assistant restarts (homeassistant/status), opening and closing times.
// Modified by sqidram (2026) for Haven-io: radio diagnostics (Scan 2W button, discovered and unknown devices, radio send time), signal of each remote.
// Modified by sqidram (2026) for Haven-io: battery level, low battery and external power entities (boards with a battery).
// Modified by sqidram (2026) for Haven-io (security note F1): blind commands no longer kept by the broker (discovery "retain": false), kept commands ignored.
// Modified by sqidram (2026) for Haven-io: espMqttClient through network/mqtt_connection; discovery moved to network/ha_discovery,
// command decoding to network/mqtt_command, reconnection rules (growing delay) to network/mqtt_reconnect_logic;
// discovery sent at the pace of the network (bounded queue) instead of fixed pauses.
#include "network/mqtt.h"

#if defined(MQTT)

#include "network/mqtt_connection.h"
#include "network/mqtt_command.h"
#include "network/mqtt_reconnect_logic.h"
#include "core/firmware_version.h"
#include "devices/remote_1w.h"
#include "devices/remote_map.h"
#include "devices/heard_devices.h"
#include "devices/system_table.h"
#include "radio/tx_airtime.h"
#include <esp_timer.h>
#include "board_config.h"
#include "protocol/iohc_packet.h"
#include "protocol/iohc_crypto.h"
#include "network/version_info.h"
#include <ArduinoJson.h>
#include "core/console.h"
#include "core/log_buffer.h"
#include "display/oled.h"
#include <algorithm>
#include <cstring>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "core/nvs.h"
#include "core/battery.h"
#include "core/power_saver.h"
#include <atomic>
#include "network/wifi_connection.h"

static constexpr uint32_t HEARTBEAT_INTERVAL_MS = 60000;
// Discovery burst after a connection: the next device is announced once the messages of the
// previous one have left (at most this many waiting), so the queue never takes much memory.
static constexpr size_t DISCOVERY_QUEUE_LIMIT = 8;
static constexpr uint32_t DISCOVERY_QUEUE_WAIT_MS = 5000;
#if defined(BATTERY_ADC_PIN)
static constexpr bool HAS_BATTERY = true;
#else
static constexpr bool HAS_BATTERY = false;
#endif

static TaskHandle_t s_mqttSchedulerTask = nullptr;
static std::atomic<bool> s_heartbeatEnabled{false};
static std::atomic<uint32_t> s_nextHeartbeatAtMs{0};
static std::atomic<uint32_t> s_failures{0};  // failed connection attempts in a row
static TaskHandle_t s_mqttPostConnectTask = nullptr;
// haven-io: protects the "task already started?" test (from djbenbe, commit 1e7d70c)
static portMUX_TYPE s_connectMux = portMUX_INITIALIZER_UNLOCKED;

static void mqttSchedulerTask(void *);
static void mqttPostConnectTask(void *);
static void publishEverything();
static void publishUnknownDevices();
static void publishTxAirtime();
static void publishBattery();

static MqttConnection &connection() { return MqttConnection::getInstance(); }

bool mqttConnected() { return connection().connected(); }

// ---- haven-io (audit E2): MQTT settings shared between tasks ----
// The console and the web interface change the settings (setMqttSettings), every
// task reads them (getMqttSettings, mqttDiscoveryTopic): always under s_settingsMutex.
// The connection keeps its own copy, changed only by the MQTT task while disconnected.
static SemaphoreHandle_t s_settingsMutex = xSemaphoreCreateMutex();
static std::atomic<bool> s_reconfigure{false};      // settings changed: reconnect with them
static std::atomic<bool> s_connectRequested{false}; // connect now (Wi-Fi up, new settings)

MqttSettings getMqttSettings() {
    xSemaphoreTake(s_settingsMutex, portMAX_DELAY);
    MqttSettings s{mqtt_server, mqtt_port, mqtt_user, mqtt_password, mqtt_client_id, mqtt_discovery_topic};
    xSemaphoreGive(s_settingsMutex);
    return s;
}

std::string mqttDiscoveryTopic() {
    xSemaphoreTake(s_settingsMutex, portMAX_DELAY);
    std::string topic = mqtt_discovery_topic;
    xSemaphoreGive(s_settingsMutex);
    return topic;
}

static void saveIfChanged(const char *key, std::string &current, const std::string &value, bool &changed) {
    if (current == value) return;
    current = value;
    nvs_write_string(key, current);
    changed = true;
}

void setMqttSettings(const MqttSettings &s) {
    bool connectionChanged = false;
    bool discoveryChanged = false;
    xSemaphoreTake(s_settingsMutex, portMAX_DELAY);
    saveIfChanged(NVS_KEY_MQTT_SERVER, mqtt_server, s.server, connectionChanged);
    saveIfChanged(NVS_KEY_MQTT_USER, mqtt_user, s.user, connectionChanged);
    saveIfChanged(NVS_KEY_MQTT_PASSWORD, mqtt_password, s.password, connectionChanged);
    saveIfChanged(NVS_KEY_MQTT_CLIENT_ID, mqtt_client_id, s.clientId, connectionChanged);
    saveIfChanged(NVS_KEY_MQTT_DISCOVERY, mqtt_discovery_topic, s.discoveryTopic, discoveryChanged);
    if (mqtt_port != s.port) {
        mqtt_port = s.port;
        nvs_write_u16(NVS_KEY_MQTT_PORT, mqtt_port);
        connectionChanged = true;
    }
    xSemaphoreGive(s_settingsMutex);

    if (connectionChanged) {
        logInfo("MQTT settings changed, reconnecting");
        s_reconfigure.store(true);
        if (s_mqttSchedulerTask) xTaskNotifyGive(s_mqttSchedulerTask);
    }
    if (discoveryChanged && mqttStatus == ConnState::Connected) {
        publishEverything();  // the discovery under the new topic
    }
}

// MQTT task only (or initMqtt before the task exists), while disconnected.
static void applySettingsToConnection() {
    const MqttSettings s = getMqttSettings();
    connection().configure({s.server, s.port, s.user, s.password, s.clientId});
}

static void startHeartbeat() {
    s_heartbeatEnabled.store(true);
    s_nextHeartbeatAtMs.store(millis() + HEARTBEAT_INTERVAL_MS);
}

static void stopHeartbeat() {
    s_heartbeatEnabled.store(false);
}

// ---- Home Assistant discovery ----

static HaDiscovery discovery() {
    return HaDiscovery(connection(), mqttDiscoveryTopic(),
                       {firmwareVersion(), BOARD_NAME, WiFi.localIP().toString().c_str(),
                        WiFi.macAddress().c_str(), HAS_BATTERY});
}

void publishBlindDiscovery(const BlindDiscovery &blind) {
    if (mqttConnected()) discovery().publishBlind(blind);
}

void removeDiscovery(const std::string &id) {
    if (mqttConnected()) discovery().removeBlind(id);
}

void publishRemoteDiscovery(const std::string &id, const std::string &name) {
    if (mqttConnected()) discovery().publishRemote(id, name);
}

void removeRemoteDiscovery(const std::string &id) {
    if (mqttConnected()) discovery().removeRemote(id);
}

// ---- States ----

static void publishJson(const char *topic, const JsonDocument &doc) {
    std::string payload;
    serializeJson(doc, payload);
    connection().publish(topic, payload, true);
}

void publishRemoteSignal(const std::string &id, int16_t rssiDbm) {
    if (!mqttConnected()) return;
    connection().publish(remoteSignalTopic(id), std::to_string(rssiDbm), true);
}

void publishRemoteEvent(const std::string &id, const char *button) {
    if (!mqttConnected()) return;
    JsonDocument doc;
    doc["event_type"] = button;
    std::string payload;
    serializeJson(doc, payload);
    connection().publish(remoteEventTopic(id), payload, false);
}

void publishDiscoveredDevices() {
    if (!mqttConnected()) return;
    const auto list = IOHC::iohcSystemTable::getInstance()->entries();
    JsonDocument doc;
    doc["count"] = list.size();
    JsonArray devices = doc["devices"].to<JsonArray>();
    for (const auto &[address, description] : list) {
        JsonObject d = devices.add<JsonObject>();
        d["address"] = address;
        d["description"] = description;
    }
    publishJson(DISCOVERED_TOPIC, doc);
}

// Devices heard on the radio that are neither a linked remote, nor a known 2W device, nor a
// discovered one: other io-homecontrol devices, at home or at the neighbours'.
static void publishUnknownDevices() {
    const int64_t nowUs = esp_timer_get_time();
    const time_t now = logClockNow();
    JsonDocument doc;
    JsonArray devices = doc["devices"].to<JsonArray>();
    for (const auto &h : IOHC::getHeardDevices()) {
        if (h.known) continue;
        JsonObject d = devices.add<JsonObject>();
        d["address"] = bytesToHexString(h.node, sizeof(h.node));
        if (h.rssi != 0) d["rssi"] = h.rssi;
        d["last"] = h.action;
        const auto secondsAgo = static_cast<long>((nowUs - h.lastHeardUs) / 1000000LL);
        d["seconds_ago"] = secondsAgo;
        if (now) {
            const time_t seen = now - secondsAgo;
            struct tm t{};
            localtime_r(&seen, &t);
            char text[24];
            strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &t);
            d["last_seen"] = text;
        }
    }
    doc["count"] = devices.size();
    publishJson(UNKNOWN_DEVICES_TOPIC, doc);
}

static void publishTxAirtime() {
    const uint32_t usedMs = IOHC::txAirtimeLastHourMs();
    JsonDocument doc;
    doc["percent"] = static_cast<float>(usedMs) / 36000.0f;  // share of the last hour (3 600 000 ms)
    doc["used_ms"] = usedMs;
    doc["limit_percent"] = TX_AIRTIME_LIMIT_PERCENT;
    publishJson(TX_AIRTIME_TOPIC, doc);
}

#if defined(BATTERY_ADC_PIN)
static void publishBattery() {
    const BatteryStatus battery = getBatteryStatus();
    if (!battery.measured || !battery.present) return;  // nothing while no battery is connected
    JsonDocument doc;
    doc["percent"] = battery.percent;
    doc["voltage"] = battery.millivolts / 1000.0;
    doc["low"] = batteryLow(battery, LOW_BATTERY_PERCENT);
    doc["external_power"] = !runsOnBattery(battery);
    doc["power_saving"] = isPowerSaveActive();
    publishJson(BATTERY_TOPIC, doc);
}
#else
static void publishBattery() {}
#endif

static void publishHeartbeat() { connection().publish(AVAILABILITY_TOPIC, "online", true); }

static void publishFreeMem() {
    connection().publish(FREE_MEM_TOPIC, std::to_string(esp_get_free_heap_size()), true);
}

static void publishWifiStrength() {
    connection().publish(WIFI_STRENGTH_TOPIC, std::to_string(wifiStatus.rssi), true);
}

static void publishIpAddress() {
    connection().publish(IP_ADDRESS_TOPIC, WiFi.localIP().toString().c_str(), true);
}

void publishVersionInfo() {
    if (mqttStatus != ConnState::Connected || !mqttConnected()) return;

    const VersionInfoSnapshot info = getVersionInfo();
    JsonDocument attributes;
    attributes["latest_version"] = info.latestVersion;
    attributes["release_url"] = info.releaseUrl;
    attributes["version_check_error"] = info.error;
    attributes["current_is_dev"] = info.currentIsDev;
    attributes["version_check_completed"] = info.checkCompleted;
    attributes["version_check_ok"] = info.checkOk;
    attributes["update_available"] = info.updateAvailable;

    connection().publish(VERSION_TOPIC, info.version, true);
    publishJson(VERSION_ATTRIBUTES_TOPIC, attributes);

    // State of the update entity. Without a successful check there is no latest_version, and
    // release_summary says why (for example: no release published yet).
    JsonDocument update;
    update["installed_version"] = info.version;
    if (!info.latestVersion.empty()) update["latest_version"] = info.latestVersion;
    update["title"] = GATEWAY_NAME " firmware";
    if (!info.releaseUrl.empty()) update["release_url"] = info.releaseUrl;
    if (!info.error.empty()) update["release_summary"] = info.error;
    publishJson(FIRMWARE_UPDATE_TOPIC, update);
}

void publishCoverState(const std::string &id, const char *state) {
    connection().publish(blindTopic(id, "state"), state, true);
}

void publishCoverPosition(const std::string &id, float position) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%.0f", position);
    connection().publish(blindTopic(id, "position"), buf, true);
}

void publishFrame(const std::string &json) {
    if (!mqttConnected()) return;
    connection().publish(FRAME_TOPIC, json, false, MqttPublisher::Qos::AtLeastOnce);
    connection().publish(frameStateTopic(mqttDiscoveryTopic()), json, false);
}

void publishRadioLogEvent(const IOHC::iohcPacket *packet, const char *direction) {
    if (!packet || !direction || !mqttConnected() ||
        packet->buffer_length < sizeof(IOHC::_header)) {
        return;
    }
    const bool oneWay = packet->payload.packet.header.CtrlByte1.asStruct.Protocol == 1;
    const bool isTx = strcmp(direction, "TX") == 0;

    JsonDocument doc;
    doc["event_type"] = oneWay ? (isTx ? "1w_tx" : "1w_rx") : (isTx ? "2w_tx" : "2w_rx");
    doc["protocol"] = oneWay ? "1W" : "2W";
    doc["direction"] = isTx ? "TX" : "RX";
    doc["from"] = bytesToHexString(packet->payload.packet.header.source, 3);
    doc["to"] = bytesToHexString(packet->payload.packet.header.target, 3);
    doc["cmd"] = bytesToHexString(&packet->payload.packet.header.cmd, 1);
    doc["frequency"] = packet->frequency;
    doc["timestamp_ms"] = millis();
    const uint8_t dataLength = packet->buffer_length > sizeof(IOHC::_header)
        ? packet->buffer_length - sizeof(IOHC::_header) : 0;
    doc["data"] = dataLength
        ? bytesToHexString(packet->payload.buffer + sizeof(IOHC::_header), dataLength) : "";

    std::string payload;
    serializeJson(doc, payload);
    connection().publish(RADIO_LOG_TOPIC, payload, false);
}

// ---- Everything at once, after a connection or when Home Assistant restarts ----

// Heavy (every entity of every device): done in its own task, never in the network task.
static void publishEverything() {
    if (mqttStatus != ConnState::Connected) return;
    // Test and reserve in a single operation: two simultaneous calls must not start two tasks.
    taskENTER_CRITICAL(&s_connectMux);
    const bool shouldSpawn = (s_mqttPostConnectTask == nullptr);
    if (shouldSpawn) {
        s_mqttPostConnectTask = reinterpret_cast<TaskHandle_t>(1);  // reserved
    }
    taskEXIT_CRITICAL(&s_connectMux);
    if (!shouldSpawn) return;  // already running

    TaskHandle_t handle = nullptr;
    const BaseType_t result = xTaskCreatePinnedToCore(mqttPostConnectTask, "mqttPostConnect", 4096,
                                                      nullptr, 1 /* low priority */, &handle, tskNO_AFFINITY);
    if (result != pdPASS) {
        taskENTER_CRITICAL(&s_connectMux);
        s_mqttPostConnectTask = nullptr;
        taskEXIT_CRITICAL(&s_connectMux);
    }
}

// Waits for the messages of the previous device to leave; false if the connection is lost.
static bool drainDiscoveryQueue() {
    return connection().waitForQueueBelow(DISCOVERY_QUEUE_LIMIT, DISCOVERY_QUEUE_WAIT_MS) || mqttConnected();
}

static void publishEverythingNow() {
    HaDiscovery ha = discovery();
    ha.publishGateway();
    if (!drainDiscoveryQueue()) return;

    for (const auto &r : IOHC::iohcRemote1W::getInstance()->getRemotes()) {  // copy
        const std::string id = bytesToHexString(r.node, sizeof(r.node));
        ha.publishBlind({id, r.name.empty() ? r.description : r.name, r.deviceClass, r.area,
                         r.travelTime, r.travelTimeDown});
        const float position = r.positionTracker.getPosition();
        publishCoverPosition(id, position);
        publishCoverState(id, position >= 99.5f ? "OPEN" : (position <= 0.5f ? "CLOSE" : "STOP"));
        if (!drainDiscoveryQueue()) return;
    }
    for (const auto &e : IOHC::iohcRemoteMap::getInstance()->getEntries()) {  // copy
        ha.publishRemote(bytesToHexString(e.node, sizeof(e.node)), e.name);
        if (!drainDiscoveryQueue()) return;
    }
    startHeartbeat();
    publishHeartbeat();
    publishFreeMem();
    publishWifiStrength();
    publishIpAddress();
    publishVersionInfo();
    publishDiscoveredDevices();
    publishUnknownDevices();
    publishTxAirtime();
    publishBattery();
}

static void mqttPostConnectTask(void * /*arg*/) {
    publishEverythingNow();
    taskENTER_CRITICAL(&s_connectMux);
    s_mqttPostConnectTask = nullptr;
    taskEXIT_CRITICAL(&s_connectMux);
    vTaskDelete(nullptr);
}

// ---- Received messages ----

static void runBlindCommand(const MqttCommand &command, const std::string &topic) {
    using Action = MqttCommand::Action;
    auto *blinds = IOHC::iohcRemote1W::getInstance();
    const std::string description = blinds->descriptionOf(command.blindId);
    if (description.empty()) {
        logWarning("MQTT: unknown device %s", command.blindId.c_str());
        return;
    }
    // Same arguments as the console: <command> <blind> [value].
    auto run = [&](IOHC::RemoteButton button, const char *name, const std::string &value = "") {
        Tokens t{name, description};
        if (!value.empty()) t.push_back(value);
        blinds->cmd(button, &t);
    };
    switch (command.action) {
        case Action::Open: run(IOHC::RemoteButton::Open, "open"); break;
        case Action::Close: run(IOHC::RemoteButton::Close, "close"); break;
        case Action::Stop: run(IOHC::RemoteButton::Stop, "stop"); break;
        case Action::Vent: run(IOHC::RemoteButton::Vent, "vent"); break;
        case Action::Force: run(IOHC::RemoteButton::ForceOpen, "force"); break;
        case Action::Position: run(IOHC::RemoteButton::Absolute, "absolute", std::to_string(command.value)); break;
        case Action::Pair: run(IOHC::RemoteButton::Pair, "pair"); break;
        case Action::Add: run(IOHC::RemoteButton::Add, "add"); break;
        case Action::Remove: run(IOHC::RemoteButton::Remove, "remove"); break;
        case Action::OpeningTime:
        case Action::ClosingTime: {
            // One of the two times changes, the other one is kept (setTravelTime publishes both).
            const auto list = blinds->getRemotes();
            const auto blind = std::find_if(list.begin(), list.end(), [&](const IOHC::iohcRemote1W::remote &r) {
                return r.description == description;
            });
            if (blind == list.end()) break;
            const bool closing = command.action == Action::ClosingTime;
            blinds->setTravelTime(description, closing ? blind->travelTime : command.value,
                                  closing ? command.value : blind->travelTimeDown);
            break;
        }
        case Action::None: break;
    }
    // Clear a command sent as retained by another client, so that the broker does not keep it.
    connection().clearRetained(topic);
}

// Network task.
static void onMqttMessage(const MqttMessage &message) {
    const std::string topic(message.topic);
    const MqttCommand command = decodeMqttCommand(topic, message.payload, message.total, message.whole(),
                                                  message.retained, homeAssistantStatusTopic(mqttDiscoveryTopic()));
    using Kind = MqttCommand::Kind;
    switch (command.kind) {
        case Kind::Empty:
        case Kind::HomeAssistantOther:
            return;
        case Kind::Refused:
            logWarning("MQTT: message on %s ignored (%u bytes)", topic.c_str(), static_cast<unsigned>(message.total));
            return;
        case Kind::HomeAssistantOnline:
            publishEverything();
            return;
        case Kind::StaleRetained:
            logWarning("MQTT: old command on %s ignored (kept by the broker)", topic.c_str());
            connection().clearRetained(topic);
            return;
        case Kind::Unknown:
            logWarning("MQTT: not handled: %s %s", topic.c_str(), std::string(message.payload).c_str());
            return;
        case Kind::Scan2W: {
            logInfo("Received MQTT %s", topic.c_str());
            Tokens scan{"discovery"};  // same command as the console (refused over the send time limit)
            Cmd::execute(scan);
            return;
        }
        case Kind::Blind:
            logInfo("Received MQTT %s %s", topic.c_str(), std::string(message.payload).c_str());
            runBlindCommand(command, topic);
            return;
    }
}

// ---- Connection ----

// Network task.
static void onMqttConnected() {
    const MqttEndpoint &e = connection().endpoint();
    logInfo("Connected to MQTT at %s:%u", e.server.c_str(), static_cast<unsigned>(e.port));
    s_failures.store(0);
    mqttStatus = ConnState::Connected;
    updateDisplayStatus();

    for (const char *suffix : {"+/set", "+/position/set", "+/pair", "+/add", "+/remove",
                               "+/travel_time/set", "+/travel_time_down/set"}) {
        connection().subscribe((std::string(MQTT_PREFIX) + suffix).c_str());
    }
    connection().subscribe(homeAssistantStatusTopic(mqttDiscoveryTopic()).c_str());
    connection().subscribe(SCAN_2W_TOPIC);

    publishEverything();
}

// Network task.
static void onMqttDisconnected(const char *reason) {
    const bool wasConnecting = mqttStatus == ConnState::Connecting;
    if (wasConnecting) s_failures.fetch_add(1);
    const uint32_t retryS = mqttRetryDelayMs(s_failures.load()) / 1000;
    logWarning("Disconnected from MQTT (%s), next attempt in %u s", reason, static_cast<unsigned>(retryS));
    mqttStatus = ConnState::Disconnected;
    updateDisplayStatus();
    stopHeartbeat();
}

// MQTT task only.
static void connectNow() {
    const MqttEndpoint &e = connection().endpoint();
    logInfo("Connecting to MQTT at %s:%u...", e.server.c_str(), static_cast<unsigned>(e.port));
    mqttStatus = ConnState::Connecting;
    updateDisplayStatus();
    if (!connection().connect()) {  // not even started: not enough memory
        logWarning("MQTT: connection not started");
        s_failures.fetch_add(1);
        mqttStatus = ConnState::Disconnected;
        updateDisplayStatus();
    }
}

// haven-io (audit E2): any task asks, the MQTT task connects.
void connectToMqtt() {
    s_connectRequested.store(true);
    if (s_mqttSchedulerTask) xTaskNotifyGive(s_mqttSchedulerTask);
}

static void mqttSchedulerTask(void *) {
    bool disconnectSent = false;   // new settings: DISCONNECT already asked
    uint32_t lastAttemptMs = 0;
    while (true) {
        // Wakes up every second, or at once on connectToMqtt() / setMqttSettings().
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
        const uint32_t now = millis();

        const MqttLinkView link{connection().disconnected(), mqttStatus == ConnState::Connecting,
                                WiFi.status() == WL_CONNECTED, !connection().endpoint().server.empty(),
                                s_reconfigure.load(), disconnectSent, s_connectRequested.load(),
                                now, lastAttemptMs, s_failures.load()};
        switch (nextMqttStep(link)) {
            case MqttStep::Disconnect:
                connection().disconnect(mqttStatus != ConnState::Connected);  // force while still connecting
                disconnectSent = true;
                break;
            case MqttStep::ApplySettings:
                s_reconfigure.store(false);
                disconnectSent = false;
                applySettingsToConnection();
                s_failures.store(0);
                connectToMqtt();  // next turn, at once
                break;
            case MqttStep::Connect:
                s_connectRequested.store(false);
                lastAttemptMs = now;
                connectNow();
                break;
            case MqttStep::Wait:
                break;
        }

        if (s_heartbeatEnabled.load() && static_cast<int32_t>(now - s_nextHeartbeatAtMs.load()) >= 0) {
            s_nextHeartbeatAtMs.store(now + HEARTBEAT_INTERVAL_MS);
            if (mqttStatus == ConnState::Connected && mqttConnected()) {
                publishHeartbeat();
                publishFreeMem();
                publishWifiStrength();
                publishUnknownDevices();
                publishTxAirtime();
                publishBattery();
            }
        }
    }
}

static void storeHardcodedConfigValue(const char *desc, const char *key, std::string &value) {
    if (!nvs_read_string(key, value)) {
        if (value.empty()) {
            logWarning("%s not set", desc);
        } else {
            nvs_write_string(key, value);
        }
    }
}

void initMqtt() {
    storeHardcodedConfigValue("MQTT server", NVS_KEY_MQTT_SERVER, mqtt_server);
    storeHardcodedConfigValue("MQTT user", NVS_KEY_MQTT_USER, mqtt_user);
    storeHardcodedConfigValue("MQTT password", NVS_KEY_MQTT_PASSWORD, mqtt_password);
    storeHardcodedConfigValue("MQTT discovery", NVS_KEY_MQTT_DISCOVERY, mqtt_discovery_topic);
    storeHardcodedConfigValue("MQTT client id", NVS_KEY_MQTT_CLIENT_ID, mqtt_client_id);

    if (!nvs_read_u16(NVS_KEY_MQTT_PORT, mqtt_port)) {
        nvs_write_u16(NVS_KEY_MQTT_PORT, mqtt_port);
    }

    connection().begin(AVAILABILITY_TOPIC, "offline", {onMqttConnected, onMqttDisconnected, onMqttMessage});
    applySettingsToConnection();  // the MQTT task does not exist yet: no other user

    if (xTaskCreatePinnedToCore(mqttSchedulerTask, "mqttScheduler", 4096, nullptr,
                                1, &s_mqttSchedulerTask, tskNO_AFFINITY) != pdPASS) {
        logError("Failed to create MQTT scheduler task");
        s_mqttSchedulerTask = nullptr;
        return;
    }

    if (WiFi.status() == WL_CONNECTED) {
        connectToMqtt();
    }
}
#endif // MQTT
