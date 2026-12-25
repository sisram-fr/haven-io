// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): fork names taken from user_config.h, old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: configurable "havenio/..." topics and "havenio_..." IDs (user_config.h), renaming, removal of the original project's services and stability fixes.
// Modified by sqidram (2026) for Haven-io (audit): bounded command payload on the heap; unreachable JSON console fallback removed; blind key no longer in the discovery.
// Modified by sqidram (2026) for Haven-io (audit): settings under a lock; the client is reconfigured and connected only by the MQTT task.
#include "network/mqtt.h"

#if defined(MQTT)

#include "core/firmware_version.h"
#include "devices/remote_1w.h"
#include "protocol/iohc_packet.h"
#include "protocol/iohc_crypto.h"
#include "network/version_info.h"
#include <AsyncMqttClient.h>
#include <ArduinoJson.h>
#include "core/console.h"
#include "core/log_buffer.h"
#include "display/oled.h"
#include <cstring>
#include <cstdlib>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "core/nvs.h"
#include <atomic>
#include "network/wifi_connection.h"

AsyncMqttClient mqttClient;
static const char AVAILABILITY_TOPIC[] = MQTT_PREFIX "status";
static const char FREE_MEM_TOPIC[] = MQTT_PREFIX "info/free_mem";
static const char WIFI_STRENGTH_TOPIC[] = MQTT_PREFIX "info/wifi_rssi";
static const char IP_ADDRESS_TOPIC[] = MQTT_PREFIX "info/ip";
static const char RADIO_LOG_TOPIC[] = MQTT_PREFIX "log";  // haven-io
static const char VERSION_TOPIC[] = MQTT_PREFIX "info/version";
static const char VERSION_ATTRIBUTES_TOPIC[] = MQTT_PREFIX "info/version/attributes";
static const char VERSION_LATEST_TOPIC[] = MQTT_PREFIX "info/version/latest";
static const char VERSION_CHECK_COMPLETED_TOPIC[] = MQTT_PREFIX "info/version/check_completed";
static const char VERSION_CHECK_OK_TOPIC[] = MQTT_PREFIX "info/version/check_ok";
static const char VERSION_UPDATE_AVAILABLE_TOPIC[] = MQTT_PREFIX "info/version/update_available";
// haven-io: Home Assistant IDs prefixed with MQTT_ID_PREFIX ("havenio_") to avoid any clash.
static const char GATEWAY_ID[] = MQTT_ID_PREFIX "gateway";
static const char VERSION_ENTITY_ID[] = MQTT_ID_PREFIX "version";
static const char VERSION_LATEST_ENTITY_ID[] = MQTT_ID_PREFIX "latest_version";
static const char VERSION_UPDATE_ENTITY_ID[] = MQTT_ID_PREFIX "update_available";
static TaskHandle_t s_mqttSchedulerTask = nullptr;
static std::atomic<bool> s_heartbeatEnabled{false};
static std::atomic<uint32_t> s_nextHeartbeatAtMs{0};
static uint32_t s_lastMqttConnectAttemptMs = 0;
static constexpr uint32_t MQTT_RECONNECT_INTERVAL_MS = 5000;
static constexpr size_t MQTT_MAX_COMMAND_PAYLOAD = 64;  // longest accepted command payload (bytes)
static TaskHandle_t s_mqttPostConnectTask = nullptr;
// haven-io: protects the "task already started?" test (from djbenbe, commit 1e7d70c)
static portMUX_TYPE s_connectMux = portMUX_INITIALIZER_UNLOCKED;

static void mqttSchedulerTask(void*);
static void publishIohcFrameDiscovery();
static void publishRadioLogDiscovery();
static void publishFreeMemDiscovery();
static void publishIpAddressDiscovery();
static void publishWifiStrengthDiscovery();
static void publishVersionDiscovery();
static void onMqttConnect(bool sessionPresent);
static void onMqttDisconnect(AsyncMqttClientDisconnectReason reason);
static void onMqttMessage(char *topic, char *payload,
                   AsyncMqttClientMessageProperties properties,
                   size_t len, size_t index, size_t total);
static void publishHeartbeat();
static void mqttPostConnectTask(void*);
static void handleMqttConnectImpl();

// ---- haven-io (audit E2): MQTT settings shared between tasks ----
// The console and the web interface change the settings (setMqttSettings), every
// task reads them (getMqttSettings, mqttDiscoveryTopic): always under s_settingsMutex.
// The MQTT library keeps pointers to the server, user, password and client ID: it is
// given the s_active* copies, changed only by the MQTT task while disconnected.
static SemaphoreHandle_t s_settingsMutex = xSemaphoreCreateMutex();
static std::atomic<bool> s_reconfigure{false};      // settings changed: reconnect with them
static std::atomic<bool> s_connectRequested{false}; // connect now (Wi-Fi up, new settings)
static std::string s_activeServer;
static std::string s_activeUser;
static std::string s_activePassword;
static std::string s_activeClientId;
static uint16_t s_activePort = 0;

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
        addLogMessage("MQTT settings changed, reconnecting");
        s_reconfigure.store(true);
        if (s_mqttSchedulerTask) xTaskNotifyGive(s_mqttSchedulerTask);
    }
    if (discoveryChanged && mqttStatus == ConnState::Connected) {
        handleMqttConnect();  // publish the discovery under the new topic
    }
}

// MQTT task only (or initMqtt before the task exists), while disconnected.
static void applySettingsToClient() {
    const MqttSettings s = getMqttSettings();
    s_activeServer = s.server;
    s_activeUser = s.user;
    s_activePassword = s.password;
    s_activeClientId = s.clientId;
    s_activePort = s.port;
    mqttClient.setClientId(s_activeClientId.c_str());
    mqttClient.setCredentials(s_activeUser.c_str(), s_activePassword.c_str());
    mqttClient.setServer(s_activeServer.c_str(), s_activePort);
}

static void startHeartbeat() {
    s_heartbeatEnabled.store(true);
    s_nextHeartbeatAtMs.store(millis() + 60000UL);
}

static void stopHeartbeat() {
    s_heartbeatEnabled.store(false);
}

static void storeHardcodedConfigValue(const char* desc, const char* key, std::string &value) {
    if (!nvs_read_string(key, value)) {
        if (value.empty()) {
            Serial.printf("%s not set\n", desc);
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

    mqttClient.setWill(AVAILABILITY_TOPIC, 0, true, "offline");
    applySettingsToClient();  // the MQTT task does not exist yet: no other user
    mqttClient.onConnect(onMqttConnect);
    mqttClient.onDisconnect(onMqttDisconnect);
    mqttClient.onMessage(onMqttMessage);

    if (xTaskCreatePinnedToCore(mqttSchedulerTask, "mqttScheduler", 4096, nullptr,
                                1, &s_mqttSchedulerTask, tskNO_AFFINITY) != pdPASS) {
        Serial.println("Failed to create MQTT scheduler task");
        s_mqttSchedulerTask = nullptr;
        return;
    }

    if (WiFi.status() == WL_CONNECTED) {
        connectToMqtt();
    }
}

// A blind's ID is its radio address (6 characters): it is prefixed for Home Assistant.
static std::string haId(const std::string &id) { return MQTT_ID_PREFIX + id; }

static JsonDocument createDeviceObject(const std::string &id, const std::string &name) {
    JsonDocument device;
    const bool isGateway = (id == GATEWAY_ID);
    device["identifiers"] = isGateway ? id : haId(id);
    device["name"] = name;
    device["manufacturer"] = isGateway ? "sqidram" : "io-homecontrol";
    device["model"] = isGateway ? "Haven-io (ESP32 + SX1276)" : "1W blind";
    device["sw_version"] = firmwareVersion();
    if (!isGateway) {
        device["via_device"] = GATEWAY_ID;  // blinds go through the gateway
    }
    return device;
}

static void publishVersionDiscovery() {
    JsonDocument versionDoc;
    versionDoc["name"] = "Firmware Version";
    versionDoc["unique_id"] = VERSION_ENTITY_ID;
    versionDoc["state_topic"] = VERSION_TOPIC;
    versionDoc["json_attributes_topic"] = VERSION_ATTRIBUTES_TOPIC;
    versionDoc["availability_topic"] = AVAILABILITY_TOPIC;
    versionDoc["entity_category"] = "diagnostic";
    versionDoc["icon"] = "mdi:source-branch";
    versionDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string versionPayload;
    size_t versionLen = serializeJson(versionDoc, versionPayload);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" + VERSION_ENTITY_ID + "/config").c_str(),
                       0, true, versionPayload.c_str(), versionLen);

    JsonDocument latestDoc;
    latestDoc["name"] = "Latest Firmware Version";
    latestDoc["unique_id"] = VERSION_LATEST_ENTITY_ID;
    latestDoc["state_topic"] = VERSION_LATEST_TOPIC;
    latestDoc["availability_topic"] = AVAILABILITY_TOPIC;
    latestDoc["entity_category"] = "diagnostic";
    latestDoc["icon"] = "mdi:tag-outline";
    latestDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string latestPayload;
    size_t latestLen = serializeJson(latestDoc, latestPayload);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" + VERSION_LATEST_ENTITY_ID + "/config").c_str(),
                       0, true, latestPayload.c_str(), latestLen);

    JsonDocument updateDoc;
    updateDoc["name"] = "Firmware Update Available";
    updateDoc["unique_id"] = VERSION_UPDATE_ENTITY_ID;
    updateDoc["state_topic"] = VERSION_UPDATE_AVAILABLE_TOPIC;
    updateDoc["availability_topic"] = AVAILABILITY_TOPIC;
    updateDoc["payload_on"] = "true";
    updateDoc["payload_off"] = "false";
    updateDoc["entity_category"] = "diagnostic";
    updateDoc["icon"] = "mdi:update";
    updateDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string updatePayload;
    size_t updateLen = serializeJson(updateDoc, updatePayload);
    mqttClient.publish((mqttDiscoveryTopic() + "/binary_sensor/" + VERSION_UPDATE_ENTITY_ID + "/config").c_str(),
                       0, true, updatePayload.c_str(), updateLen);
}

static void publishButtonDiscovery(const std::string &id, const std::string &name,
                                   const std::string &action) {
    JsonDocument doc;
    doc["name"] = name + " " + action;
    doc["unique_id"] = haId(id) + "_" + action;
    doc["command_topic"] = MQTT_PREFIX + id + "/" + action;
    doc["device"] = createDeviceObject(id, name);

    std::string payload;
    size_t len = serializeJson(doc, payload);

    std::string topic = mqttDiscoveryTopic() + "/button/" + haId(id) + "_" + action + "/config";
    mqttClient.publish(topic.c_str(), 0, true, payload.c_str(), len);
}

void publishTravelTimeDiscovery(const std::string &id, const std::string &name,
                                uint32_t travelTime) {
    JsonDocument doc;
    doc["name"] = name + " travel time";
    doc["unique_id"] = haId(id) + "_travel_time";
    doc["command_topic"] = MQTT_PREFIX + id + "/travel_time/set";
    doc["state_topic"] = MQTT_PREFIX + id + "/travel_time";
    doc["unit_of_measurement"] = "s";
    doc["min"] = 0;
    doc["max"] = 60;
    doc["step"] = 1;
    doc["device"] = createDeviceObject(id, name);

    std::string payload;
    size_t len = serializeJson(doc, payload);

    std::string topic = mqttDiscoveryTopic() + "/number/" + haId(id) + "_travel_time/config";
    mqttClient.publish(topic.c_str(), 0, true, payload.c_str(), len);

    // publish current value
    std::string stateTopic = MQTT_PREFIX + id + "/travel_time";
    std::string value = std::to_string(travelTime);
    mqttClient.publish(stateTopic.c_str(), 0, true, value.c_str());
}

void publishDiscovery(const std::string &id, const std::string &name) {
    JsonDocument doc;
    doc["name"] = name;
    doc["unique_id"] = haId(id);
    doc["command_topic"] = MQTT_PREFIX + id + "/set";
    doc["state_topic"] = MQTT_PREFIX + id + "/state";
    doc["position_topic"] = MQTT_PREFIX + id + "/position";
    doc["set_position_topic"] = MQTT_PREFIX + id + "/position/set";
    doc["availability_topic"] = AVAILABILITY_TOPIC;
    doc["payload_available"] = "online";
    doc["payload_not_available"] = "offline";
    doc["payload_open"] = "OPEN";
    doc["payload_close"] = "CLOSE";
    doc["payload_stop"] = "STOP";
    doc["state_closed"] = "CLOSE";
    doc["state_open"] = "OPEN";
    doc["state_closing"] = "CLOSING";
    doc["state_opening"] = "OPENING";
    doc["state_stopped"] = "STOP";
    doc["device_class"] = "blind";
    doc["optimistic"] = false;
    doc["retain"] = true;
    doc["qos"] = 0;
    doc["device"] = createDeviceObject(id, name);

    std::string payload;
    size_t len = serializeJson(doc, payload);

    std::string topic = mqttDiscoveryTopic() + "/cover/" + haId(id) + "/config";
    mqttClient.publish(topic.c_str(), 0, true, payload.c_str(), len);

    publishButtonDiscovery(id, name, "pair");
    publishButtonDiscovery(id, name, "add");
    publishButtonDiscovery(id, name, "remove");
}

void removeDiscovery(const std::string &id) {
    std::string topic = mqttDiscoveryTopic() + "/cover/" + haId(id) + "/config";
    mqttClient.publish(topic.c_str(), 0, true, "", 0);

    auto removeButton = [&](const std::string &action) {
        std::string t = mqttDiscoveryTopic() + "/button/" + haId(id) + "_" + action + "/config";
        mqttClient.publish(t.c_str(), 0, true, "", 0);
    };

    removeButton("pair");
    removeButton("add");
    removeButton("remove");

    std::string t = mqttDiscoveryTopic() + "/number/" + haId(id) + "_travel_time/config";
    mqttClient.publish(t.c_str(), 0, true, "", 0);
}

void publishHeartbeat() {
    mqttClient.publish(AVAILABILITY_TOPIC, 0, true, "online");
}

void publishFreeMem() {
    mqttClient.publish(FREE_MEM_TOPIC, 0, true, std::to_string(esp_get_free_heap_size()).c_str());
}

void publishWifiStrength() {
    mqttClient.publish(WIFI_STRENGTH_TOPIC, 0, true, std::to_string(wifiStatus.rssi).c_str());
}

void publishIpAddress() {
    mqttClient.publish(IP_ADDRESS_TOPIC, 0, true, WiFi.localIP().toString().c_str());
}

void publishVersionInfo() {
    if (mqttStatus != ConnState::Connected || !mqttClient.connected()) {
        return;
    }

    const VersionInfoSnapshot info = getVersionInfo();
    JsonDocument attributesDoc;
    attributesDoc["latest_version"] = info.latestVersion;
    attributesDoc["release_url"] = info.releaseUrl;
    attributesDoc["version_check_error"] = info.error;
    attributesDoc["current_is_dev"] = info.currentIsDev;
    attributesDoc["version_check_completed"] = info.checkCompleted;
    attributesDoc["version_check_ok"] = info.checkOk;
    attributesDoc["update_available"] = info.updateAvailable;
    std::string attributesPayload;
    size_t attributesLen = serializeJson(attributesDoc, attributesPayload);

    mqttClient.publish(VERSION_TOPIC, 0, true, info.version.c_str());
    mqttClient.publish(VERSION_ATTRIBUTES_TOPIC, 0, true,
                       attributesPayload.c_str(), attributesLen);
    mqttClient.publish(VERSION_LATEST_TOPIC, 0, true, info.latestVersion.c_str());
    mqttClient.publish(VERSION_CHECK_COMPLETED_TOPIC, 0, true,
                       info.checkCompleted ? "true" : "false");
    mqttClient.publish(VERSION_CHECK_OK_TOPIC, 0, true,
                       info.checkOk ? "true" : "false");
    mqttClient.publish(VERSION_UPDATE_AVAILABLE_TOPIC, 0, true,
                       info.updateAvailable ? "true" : "false");
}

void publishCoverState(const std::string &id, const char *state) {
    std::string topic = MQTT_PREFIX + id + "/state";
    mqttClient.publish(topic.c_str(), 0, true, state);
}

void publishCoverPosition(const std::string &id, float position) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%.0f", position);
    std::string topic = MQTT_PREFIX + id + "/position";
    mqttClient.publish(topic.c_str(), 0, true, buf);
}

// ==== IMPORTANT: scheduler that moves the heavy work into its own task ====
void handleMqttConnect() {
    if (mqttStatus != ConnState::Connected) return;
    // Test and reserve in a single operation: two simultaneous calls
    // must not start two tasks.
    taskENTER_CRITICAL(&s_connectMux);
    const bool shouldSpawn = (s_mqttPostConnectTask == nullptr);
    if (shouldSpawn) {
        s_mqttPostConnectTask = reinterpret_cast<TaskHandle_t>(1); // reserved
    }
    taskEXIT_CRITICAL(&s_connectMux);
    if (!shouldSpawn) return; // already running

    TaskHandle_t handle = nullptr;
    const BaseType_t result = xTaskCreatePinnedToCore(
        mqttPostConnectTask,
        "mqttPostConnect",
        4096,      // stack
        nullptr,
        1,         // low priority
        &handle,
        tskNO_AFFINITY
    );
    if (result != pdPASS) {
        taskENTER_CRITICAL(&s_connectMux);
        s_mqttPostConnectTask = nullptr;
        taskEXIT_CRITICAL(&s_connectMux);
    }
}

static void mqttPostConnectTask(void* /*arg*/) {
    handleMqttConnectImpl();     // former body of handleMqttConnect()
    taskENTER_CRITICAL(&s_connectMux);
    s_mqttPostConnectTask = nullptr;
    taskEXIT_CRITICAL(&s_connectMux);
    vTaskDelete(nullptr);
}

static void handleMqttConnectImpl() {
    publishFreeMemDiscovery();
    publishIpAddressDiscovery();
    publishWifiStrengthDiscovery();
    // Publish the 'frame' sensor discovery first, so the state publish has an entity right away
    publishIohcFrameDiscovery();
    publishRadioLogDiscovery();
    publishVersionDiscovery();
    const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
    for (const auto &r : remotes) {
        std::string id = bytesToHexString(r.node, sizeof(r.node));
        std::string name = r.name.empty() ? r.description : r.name;
        publishDiscovery(id, name);
        publishTravelTimeDiscovery(id, name, r.travelTime);
        const float position = r.positionTracker.getPosition();
        publishCoverPosition(id, position);
        publishCoverState(id, position >= 99.5f ? "OPEN" :
                              (position <= 0.5f ? "CLOSE" : "STOP"));
        vTaskDelay(pdMS_TO_TICKS(200)); // throttle per device
    }
    startHeartbeat();
    publishHeartbeat();
    publishFreeMem();
    publishWifiStrength();
    publishIpAddress();
    publishVersionInfo();
}

// MQTT task only: starts a connection with the active settings.
static void connectNow() {
    if (mqttClient.connected() || mqttStatus == ConnState::Connecting) {
        return;  // Avoid parallel connection attempts
    }
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi not connected, skipping MQTT connection");
        return;
    }
    if (s_activeServer.empty()) {
        Serial.println("MQTT server not configured");
        return;
    }
    s_lastMqttConnectAttemptMs = millis();
    Serial.printf("Connecting to MQTT at %s:%u...\n", s_activeServer.c_str(), s_activePort);
    addLogMessage(String("Connecting to MQTT at ") + s_activeServer.c_str() + ":" + String(s_activePort));
    mqttStatus = ConnState::Connecting;
    updateDisplayStatus();
    mqttClient.connect();
}

// haven-io (audit E2): any task asks, the MQTT task connects (before: the Wi-Fi
// task, the console and the web interface connected the client themselves).
void connectToMqtt() {
    s_connectRequested.store(true);
    if (s_mqttSchedulerTask) xTaskNotifyGive(s_mqttSchedulerTask);
}

void onMqttConnect(bool sessionPresent) {
    Serial.println("Connected to MQTT.");
    addLogMessage(String("Connected to MQTT at ") + s_activeServer.c_str() + ":" + String(s_activePort));
    mqttStatus = ConnState::Connected;
    updateDisplayStatus();


    mqttClient.subscribe(MQTT_PREFIX "+/set", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/position/set", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/pair", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/add", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/remove", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/travel_time/set", 0);


    // Important: discovery/subscribes/heartbeat now go through the worker task
    handleMqttConnect();
}

void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
    Serial.print("Disconnected from MQTT. Reason: ");
    Serial.println(static_cast<uint8_t>(reason));
    addLogMessage(String("Disconnected from MQTT (reason ") + String(static_cast<uint8_t>(reason)) + ")");
    mqttStatus = ConnState::Disconnected;
    updateDisplayStatus();
    stopHeartbeat();
}

static void mqttSchedulerTask(void*) {
    bool disconnectSent = false;  // settings change: DISCONNECT already asked
    while (true) {
        // Wakes up every second, or at once on connectToMqtt() / setMqttSettings().
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));

        const uint32_t now = millis();

        // haven-io (audit E2): new settings: disconnect first, then give them to the
        // library once it no longer uses the old ones, then connect at once.
        if (s_reconfigure.load()) {
            if (mqttStatus == ConnState::Disconnected && !mqttClient.connected()) {
                s_reconfigure.store(false);
                disconnectSent = false;
                applySettingsToClient();
                s_connectRequested.store(true);
            } else {
                if (!disconnectSent) {
                    mqttClient.disconnect(mqttStatus != ConnState::Connected);  // force while still connecting
                    disconnectSent = true;
                }
                continue;  // check again on the next turn (every second)
            }
        }

        const bool retryDue = static_cast<int32_t>(now - s_lastMqttConnectAttemptMs) >=
                              static_cast<int32_t>(MQTT_RECONNECT_INTERVAL_MS);
        if (mqttStatus == ConnState::Disconnected && WiFi.status() == WL_CONNECTED &&
            (s_connectRequested.exchange(false) || retryDue)) {
            connectNow();
        }

        if (s_heartbeatEnabled.load() &&
            static_cast<int32_t>(now - s_nextHeartbeatAtMs.load()) >= 0) {
            s_nextHeartbeatAtMs.store(now + 60000UL);
            if (mqttStatus == ConnState::Connected && mqttClient.connected()) {
                publishHeartbeat();
                publishFreeMem();
                publishWifiStrength();
            }
        }
    }
}

static void publishIohcFrameDiscovery() {
    JsonDocument configDoc;
    configDoc["name"] = "IOHC Frame";
    configDoc["state_topic"] = mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "frame/state";
    configDoc["unique_id"] = MQTT_ID_PREFIX "frame";
    configDoc["json_attributes_topic"] = mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "frame/state";
    configDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string cfg;
    size_t cfgLen = serializeJson(configDoc, cfg);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "frame/config").c_str(),
                       0, true, cfg.c_str(), cfgLen);
}

void publishRadioLogEvent(const IOHC::iohcPacket *packet, const char *direction) {
    if (!packet || !direction || !mqttClient.connected() ||
        packet->buffer_length < sizeof(IOHC::_header)) {
        return;
    }
    const bool oneWay = packet->payload.packet.header.CtrlByte1.asStruct.Protocol == 1;
    const bool isTx = strcmp(direction, "TX") == 0;
    const char *protocol = oneWay ? "1W" : "2W";
    const std::string command = bytesToHexString(&packet->payload.packet.header.cmd, 1);

    JsonDocument doc;
    doc["event_type"] = oneWay ? (isTx ? "1w_tx" : "1w_rx") : (isTx ? "2w_tx" : "2w_rx");
    doc["protocol"] = protocol;
    doc["direction"] = isTx ? "TX" : "RX";
    doc["from"] = bytesToHexString(packet->payload.packet.header.source, 3);
    doc["to"] = bytesToHexString(packet->payload.packet.header.target, 3);
    doc["cmd"] = command;
    doc["frequency"] = packet->frequency;
    doc["timestamp_ms"] = millis();
    const uint8_t dataLength = packet->buffer_length > sizeof(IOHC::_header)
        ? packet->buffer_length - sizeof(IOHC::_header) : 0;
    doc["data"] = dataLength
        ? bytesToHexString(packet->payload.buffer + sizeof(IOHC::_header), dataLength) : "";

    std::string payload;
    const size_t length = serializeJson(doc, payload);
    mqttClient.publish(RADIO_LOG_TOPIC, 0, false, payload.c_str(), length);
}

static void publishRadioLogDiscovery() {
    JsonDocument doc;
    doc["name"] = "IOHC Radio Log";
    doc["unique_id"] = MQTT_ID_PREFIX "radio_log";
    doc["state_topic"] = RADIO_LOG_TOPIC;
    JsonArray eventTypes = doc["event_types"].to<JsonArray>();
    eventTypes.add("1w_rx");
    eventTypes.add("1w_tx");
    eventTypes.add("2w_rx");
    eventTypes.add("2w_tx");
    doc["availability_topic"] = AVAILABILITY_TOPIC;
    doc["payload_available"] = "online";
    doc["payload_not_available"] = "offline";
    doc["icon"] = "mdi:radio-tower";
    doc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string payload;
    const size_t length = serializeJson(doc, payload);
    mqttClient.publish((mqttDiscoveryTopic() + "/event/" MQTT_ID_PREFIX "radio_log/config").c_str(),
                       0, true, payload.c_str(), length);
}

static void publishFreeMemDiscovery() {
    JsonDocument configDoc;
    configDoc["name"] = "Free Memory";
    configDoc["state_topic"] = FREE_MEM_TOPIC;
    configDoc["unique_id"] = MQTT_ID_PREFIX "free_mem";
    configDoc["unit_of_measurement"] = "B";
    configDoc["device_class"] = "data_size";
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:memory";
    configDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string cfg;
    size_t cfgLen = serializeJson(configDoc, cfg);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "free_mem/config").c_str(),
                       0, true, cfg.c_str(), cfgLen);
}

static void publishIpAddressDiscovery() {
    JsonDocument configDoc;
    configDoc["name"] = "IP Address";
    configDoc["state_topic"] = IP_ADDRESS_TOPIC;
    configDoc["unique_id"] = MQTT_ID_PREFIX "ip";
    configDoc["native_value"] = "str";
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:ip-network";
    configDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string cfg;
    size_t cfgLen = serializeJson(configDoc, cfg);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "ip/config").c_str(),
                       0, true, cfg.c_str(), cfgLen);
}

static void publishWifiStrengthDiscovery() {
    JsonDocument configDoc;
    configDoc["name"] = "WiFi RSSI";
    configDoc["state_topic"] = WIFI_STRENGTH_TOPIC;
    configDoc["unique_id"] = MQTT_ID_PREFIX "wifi_rssi";
    configDoc["native_value"] = "int";
    configDoc["device_class"] = "signal_strength";
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:wifi";
    configDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string cfg;
    size_t cfgLen = serializeJson(configDoc, cfg);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "wifi_rssi/config").c_str(),
                       0, true, cfg.c_str(), cfgLen);
}

void onMqttMessage(char *topic, char *payload, AsyncMqttClientMessageProperties properties,
                   size_t len, size_t index, size_t total) {
    if (!topic || !payload || len == 0) return;

    // haven-io (audit C5): every command payload is a short text ("open", "42"...).
    // A message cut into several parts or longer than that is refused, and the
    // payload is copied on the heap (before: array on the stack sized by the network).
    if (index != 0 || len != total || total > MQTT_MAX_COMMAND_PAYLOAD) {
        Serial.printf("MQTT: message on %s ignored (%u bytes)\n", topic, static_cast<unsigned>(total));
        return;
    }

    std::string topicStr(topic);
    std::string payloadStr(payload, len);
    Serial.printf("Received MQTT %s %s\n", topic, payloadStr.c_str());

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/travel_time/set", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/travel_time/set", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            uint32_t tt = strtoul(payloadStr.c_str(), nullptr, 10);
            if (tt > 0) {
                IOHC::iohcRemote1W::getInstance()->setTravelTime(it->description, tt);
                std::string stateTopic = MQTT_PREFIX + id + "/travel_time";
                std::string val = std::to_string(tt);
                mqttClient.publish(stateTopic.c_str(), 0, true, val.c_str());
            }
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        }
        return;
    }

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/position/set", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/position/set", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            int openVal = atoi(payloadStr.c_str());
            openVal = std::clamp(openVal, 0, 100);
            int closeVal = 100 - openVal;
            Tokens t;
            t.push_back(std::to_string(closeVal));
            t.push_back(it->description);
            IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Absolute, &t);
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        }
        return;
    }

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/absolute/set", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/absolute/set", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            Tokens t;
            t.push_back(payloadStr);
            t.push_back(it->description);
            IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Absolute, &t);
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        }
        return;
    }

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/set", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/set", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            Tokens t;
            std::transform(payloadStr.begin(), payloadStr.end(), payloadStr.begin(), ::tolower);
            t.push_back(payloadStr);
            t.push_back(it->description);

            if (payloadStr == "open") {
                IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Open, &t);
            } else if (payloadStr == "close") {
                IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Close, &t);
            } else if (payloadStr == "stop") {
                IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Stop, &t);
            } else if (payloadStr == "vent") {
                IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Vent, &t);
            } else if (payloadStr == "force") {
                IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::ForceOpen, &t);
            } else {
                Serial.printf("*> MQTT Unknown %s <*\n", payloadStr.c_str());
            }
            // Clear retained set message
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        } else {
            Serial.printf("*> MQTT Unknown device %s <*\n", id.c_str());
        }
        return;
    }

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/pair", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/pair", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            Tokens t;
            t.push_back("pair");
            t.push_back(it->description);
            IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Pair, &t);
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        }
        return;
    }

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/add", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/add", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            Tokens t;
            t.push_back("add");
            t.push_back(it->description);
            IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Add, &t);
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        }
        return;
    }

    if (topicStr.rfind(MQTT_PREFIX, 0) == 0 && topicStr.find("/remove", MQTT_PREFIX_LEN) != std::string::npos) {
        std::string id = topicStr.substr(MQTT_PREFIX_LEN, topicStr.find("/remove", MQTT_PREFIX_LEN) - MQTT_PREFIX_LEN);
        std::transform(id.begin(), id.end(), id.begin(), ::tolower);
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto &r) {
            return bytesToHexString(r.node, sizeof(r.node)) == id;
        });
        if (it != remotes.end()) {
            Tokens t;
            t.push_back("remove");
            t.push_back(it->description);
            IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Remove, &t);
            mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        }
        return;
    }
    // haven-io (audit C5): the old fallback that ran a console command from a JSON
    // payload was never reached (every subscribed topic is handled above) and is removed.
    Serial.printf("*> MQTT topic not handled: %s <*\n", topic);
}
#endif // MQTT
