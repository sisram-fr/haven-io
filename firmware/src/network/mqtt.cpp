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
#include "network/mqtt.h"
#include "network/mqtt_topic.h"

#if defined(MQTT)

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
#include "core/battery.h"
#include "core/power_saver.h"
#include <atomic>
#include "network/wifi_connection.h"

AsyncMqttClient mqttClient;
static const char AVAILABILITY_TOPIC[] = MQTT_PREFIX "status";
static const char FREE_MEM_TOPIC[] = MQTT_PREFIX "info/free_mem";
static const char WIFI_STRENGTH_TOPIC[] = MQTT_PREFIX "info/wifi_rssi";
// haven-io: radio diagnostics of the gateway.
static const char SCAN_2W_TOPIC[] = MQTT_PREFIX "gateway/scan_2w";
static const char DISCOVERED_TOPIC[] = MQTT_PREFIX "info/discovered";
static const char UNKNOWN_DEVICES_TOPIC[] = MQTT_PREFIX "info/unknown_devices";
static const char TX_AIRTIME_TOPIC[] = MQTT_PREFIX "info/tx_airtime";
static const char IP_ADDRESS_TOPIC[] = MQTT_PREFIX "info/ip";
static const char RADIO_LOG_TOPIC[] = MQTT_PREFIX "log";  // haven-io
static const char VERSION_TOPIC[] = MQTT_PREFIX "info/version";
static const char VERSION_ATTRIBUTES_TOPIC[] = MQTT_PREFIX "info/version/attributes";
static const char FIRMWARE_UPDATE_TOPIC[] = MQTT_PREFIX "info/version/update";
#if defined(BATTERY_ADC_PIN)
static const char BATTERY_TOPIC[] = MQTT_PREFIX "info/battery";  // haven-io: JSON, see publishBattery()
#endif
// haven-io: Home Assistant IDs prefixed with MQTT_ID_PREFIX ("havenio_") to avoid any clash.
static const char GATEWAY_ID[] = MQTT_ID_PREFIX "gateway";
static const char VERSION_ENTITY_ID[] = MQTT_ID_PREFIX "version";
static const char FIRMWARE_UPDATE_ENTITY_ID[] = MQTT_ID_PREFIX "firmware_update";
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
static void publishBatteryDiscovery();
static void publishBattery();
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
        logInfo("MQTT settings changed, reconnecting");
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

    mqttClient.setWill(AVAILABILITY_TOPIC, 0, true, "offline");
    applySettingsToClient();  // the MQTT task does not exist yet: no other user
    mqttClient.onConnect(onMqttConnect);
    mqttClient.onDisconnect(onMqttDisconnect);
    mqttClient.onMessage(onMqttMessage);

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

// A blind's ID is its radio address (6 characters): it is prefixed for Home Assistant.
static std::string haId(const std::string &id) { return MQTT_ID_PREFIX + id; }

// haven-io: every entity is "unavailable" in Home Assistant when the board is gone
// (last will "offline" on AVAILABILITY_TOPIC), instead of showing its last value.
static void setAvailability(JsonDocument &doc) { doc["availability_topic"] = AVAILABILITY_TOPIC; }

// haven-io: Home Assistant announces "online" here when it starts: all is published again.
static std::string homeAssistantStatusTopic() { return mqttDiscoveryTopic() + "/status"; }

// The device card of an entity. The gateway shows its firmware, board, web page link and MAC
// address; a blind goes through the gateway and suggests its room (used by Home Assistant
// only when it creates the device).
static JsonDocument createDeviceObject(const std::string &id, const std::string &name,
                                       const std::string &area = "") {
    JsonDocument device;
    const bool isGateway = (id == GATEWAY_ID);
    device["identifiers"] = isGateway ? id : haId(id);
    device["name"] = name;
    if (isGateway) {
        device["manufacturer"] = "sqidram";
        device["model"] = "Haven-io (ESP32 + SX1276)";
        device["sw_version"] = firmwareVersion();
        device["hw_version"] = BOARD_NAME;
        device["configuration_url"] = std::string("http://") + WiFi.localIP().toString().c_str();
        JsonArray mac = device["connections"].to<JsonArray>().add<JsonArray>();
        mac.add("mac");
        mac.add(WiFi.macAddress().c_str());
    } else {
        device["manufacturer"] = "io-homecontrol";
        device["model"] = "1W blind";
        device["via_device"] = GATEWAY_ID;  // blinds go through the gateway
        if (!area.empty()) device["suggested_area"] = area;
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

    // haven-io: one Home Assistant "update" entity: installed version, latest release, link.
    // No command_topic: the board is updated from its web page or over USB, not from Home Assistant.
    JsonDocument updateDoc;
    updateDoc["name"] = "Firmware";
    updateDoc["unique_id"] = FIRMWARE_UPDATE_ENTITY_ID;
    updateDoc["state_topic"] = FIRMWARE_UPDATE_TOPIC;
    updateDoc["availability_topic"] = AVAILABILITY_TOPIC;
    updateDoc["device_class"] = "firmware";
    updateDoc["entity_category"] = "config";
    updateDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string updatePayload;
    size_t updateLen = serializeJson(updateDoc, updatePayload);
    mqttClient.publish((mqttDiscoveryTopic() + "/update/" + FIRMWARE_UPDATE_ENTITY_ID + "/config").c_str(),
                       0, true, updatePayload.c_str(), updateLen);

    // The 2 entities and 4 topics of the builds before 0.1.0, replaced by the update entity:
    // an empty retained message removes them from the broker and from Home Assistant.
    for (const char *oldConfig : {"/sensor/" MQTT_ID_PREFIX "latest_version/config",
                                  "/binary_sensor/" MQTT_ID_PREFIX "update_available/config"}) {
        mqttClient.publish((mqttDiscoveryTopic() + oldConfig).c_str(), 0, true, "");
    }
    for (const char *oldTopic : {MQTT_PREFIX "info/version/latest", MQTT_PREFIX "info/version/check_completed",
                                 MQTT_PREFIX "info/version/check_ok", MQTT_PREFIX "info/version/update_available"}) {
        mqttClient.publish(oldTopic, 0, true, "");
    }
}

// haven-io: Home Assistant puts the device name (the blind) in front of the entity name: the
// entities of a blind are named without it ("Pair", not "Volet Salon pair"), and the blind
// itself has no name of its own (null). Their unique_id, so their entity_id, do not change.
static void publishButtonDiscovery(const BlindDiscovery &blind, const std::string &action,
                                   const char *label, bool enabledByDefault = true) {
    const std::string &id = blind.id;
    JsonDocument doc;
    doc["name"] = label;
    doc["entity_category"] = "config";  // a setting, not an everyday control of the blind
    if (!enabledByDefault) doc["enabled_by_default"] = false;
    doc["unique_id"] = haId(id) + "_" + action;
    doc["command_topic"] = MQTT_PREFIX + id + "/" + action;
    setAvailability(doc);
    doc["device"] = createDeviceObject(id, blind.name, blind.area);

    std::string payload;
    size_t len = serializeJson(doc, payload);

    std::string topic = mqttDiscoveryTopic() + "/button/" + haId(id) + "_" + action + "/config";
    mqttClient.publish(topic.c_str(), 0, true, payload.c_str(), len);
}

// A travel time number: "travel_time" (opening, ID kept from before) or "travel_time_down".
static void publishTravelTimeDiscovery(const BlindDiscovery &blind, const char *key, const char *label,
                                       uint32_t seconds) {
    const std::string &id = blind.id;
    JsonDocument doc;
    doc["name"] = label;
    doc["entity_category"] = "config";
    doc["device_class"] = "duration";
    doc["unique_id"] = haId(id) + "_" + key;
    doc["command_topic"] = MQTT_PREFIX + id + "/" + key + "/set";
    doc["state_topic"] = MQTT_PREFIX + id + "/" + key;
    doc["unit_of_measurement"] = "s";
    doc["min"] = 0;
    doc["max"] = 60;
    doc["step"] = 1;
    setAvailability(doc);
    doc["device"] = createDeviceObject(id, blind.name, blind.area);

    std::string payload;
    size_t len = serializeJson(doc, payload);

    std::string topic = mqttDiscoveryTopic() + "/number/" + haId(id) + "_" + key + "/config";
    mqttClient.publish(topic.c_str(), 0, true, payload.c_str(), len);

    // publish current value
    const std::string value = std::to_string(seconds);
    mqttClient.publish((MQTT_PREFIX + id + "/" + key).c_str(), 0, true, value.c_str());
}

void publishBlindDiscovery(const BlindDiscovery &blind) {
    const std::string &id = blind.id;
    JsonDocument doc;
    doc["name"] = nullptr;  // main entity of the device: shown with the blind's name only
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
    doc["device_class"] = blind.deviceClass;  // haven-io: set per blind (before: always "blind")
    doc["optimistic"] = false;
    // haven-io (security note F1): commands are not kept by the broker. A kept command was run
    // when the gateway came back (after a Wi-Fi cut or a power cut), maybe hours later.
    doc["retain"] = false;
    doc["qos"] = 0;
    doc["device"] = createDeviceObject(id, blind.name, blind.area);

    std::string payload;
    size_t len = serializeJson(doc, payload);

    std::string topic = mqttDiscoveryTopic() + "/cover/" + haId(id) + "/config";
    mqttClient.publish(topic.c_str(), 0, true, payload.c_str(), len);

    publishButtonDiscovery(blind, "pair", "Pair");
    publishButtonDiscovery(blind, "add", "Add");
    // Unpairs the blind: hidden until enabled in Home Assistant, so it is not pressed by mistake.
    publishButtonDiscovery(blind, "remove", "Remove", false);
    publishTravelTimeDiscovery(blind, "travel_time", "Opening time", blind.travelTime);
    publishTravelTimeDiscovery(blind, "travel_time_down", "Closing time", blind.travelTimeDown);
}

// ---- Physical remotes (RemoteMap.json) ----

static std::string remoteHaId(const std::string &id) { return MQTT_ID_PREFIX "remote_" + id; }
static std::string remoteEventTopic(const std::string &id) { return MQTT_PREFIX "remote/" + id + "/event"; }
static std::string remoteSignalTopic(const std::string &id) { return MQTT_PREFIX "remote/" + id + "/rssi"; }

void publishRemoteDiscovery(const std::string &id, const std::string &name) {
    JsonDocument doc;
    doc["name"] = "Button";
    doc["unique_id"] = remoteHaId(id) + "_button";
    doc["state_topic"] = remoteEventTopic(id);
    doc["device_class"] = "button";
    JsonArray eventTypes = doc["event_types"].to<JsonArray>();
    for (const char *button : {"open", "close", "stop", "vent", "force"}) eventTypes.add(button);
    setAvailability(doc);
    JsonObject device = doc["device"].to<JsonObject>();
    device["identifiers"] = remoteHaId(id);
    device["name"] = name;
    device["manufacturer"] = "io-homecontrol";
    device["model"] = "1W remote";
    device["via_device"] = GATEWAY_ID;

    std::string payload;
    const size_t length = serializeJson(doc, payload);
    mqttClient.publish((mqttDiscoveryTopic() + "/event/" + remoteHaId(id) + "/config").c_str(),
                       0, true, payload.c_str(), length);

    // Signal level of its last press: to place the antenna, or see a remote at the edge of range.
    JsonDocument signal;
    signal["name"] = "Signal";
    signal["unique_id"] = remoteHaId(id) + "_rssi";
    signal["state_topic"] = remoteSignalTopic(id);
    signal["unit_of_measurement"] = "dBm";
    signal["device_class"] = "signal_strength";
    signal["state_class"] = "measurement";
    signal["entity_category"] = "diagnostic";
    setAvailability(signal);
    signal["device"] = device;
    payload.clear();
    const size_t signalLength = serializeJson(signal, payload);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" + remoteHaId(id) + "_rssi/config").c_str(),
                       0, true, payload.c_str(), signalLength);
}

void removeRemoteDiscovery(const std::string &id) {
    mqttClient.publish((mqttDiscoveryTopic() + "/event/" + remoteHaId(id) + "/config").c_str(), 0, true, "", 0);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" + remoteHaId(id) + "_rssi/config").c_str(), 0, true, "", 0);
    mqttClient.publish(remoteSignalTopic(id).c_str(), 0, true, "", 0);
}

void publishRemoteSignal(const std::string &id, int16_t rssiDbm) {
    if (!mqttClient.connected()) return;
    mqttClient.publish(remoteSignalTopic(id).c_str(), 0, true, std::to_string(rssiDbm).c_str());
}

// ---- Radio diagnostics of the gateway ----

// A gateway sensor whose state is "count" in a JSON message, the rest in its attributes.
static void publishListSensorDiscovery(const char *key, const char *name, const char *topic, const char *icon) {
    JsonDocument doc;
    doc["name"] = name;
    doc["unique_id"] = std::string(MQTT_ID_PREFIX) + key;
    doc["state_topic"] = topic;
    doc["json_attributes_topic"] = topic;
    doc["value_template"] = "{{ value_json.count }}";
    doc["state_class"] = "measurement";
    doc["entity_category"] = "diagnostic";
    doc["icon"] = icon;
    setAvailability(doc);
    doc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);
    std::string payload;
    const size_t length = serializeJson(doc, payload);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX + key + "/config").c_str(),
                       0, true, payload.c_str(), length);
}

static void publishRadioDiagnosticsDiscovery() {
    JsonDocument button;
    button["name"] = "Scan 2W";
    button["unique_id"] = MQTT_ID_PREFIX "scan_2w";
    button["command_topic"] = SCAN_2W_TOPIC;
    button["entity_category"] = "config";
    button["icon"] = "mdi:radar";
    setAvailability(button);
    button["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);
    std::string payload;
    size_t length = serializeJson(button, payload);
    mqttClient.publish((mqttDiscoveryTopic() + "/button/" MQTT_ID_PREFIX "scan_2w/config").c_str(),
                       0, true, payload.c_str(), length);

    publishListSensorDiscovery("discovered", "Discovered devices", DISCOVERED_TOPIC, "mdi:access-point-network");
    publishListSensorDiscovery("unknown_devices", "Unknown devices", UNKNOWN_DEVICES_TOPIC, "mdi:help-network");

    JsonDocument airtime;
    airtime["name"] = "Radio send time";
    airtime["unique_id"] = MQTT_ID_PREFIX "tx_airtime";
    airtime["state_topic"] = TX_AIRTIME_TOPIC;
    airtime["json_attributes_topic"] = TX_AIRTIME_TOPIC;
    airtime["value_template"] = "{{ value_json.percent }}";
    airtime["unit_of_measurement"] = "%";
    airtime["state_class"] = "measurement";
    airtime["entity_category"] = "diagnostic";
    airtime["icon"] = "mdi:timer-sand";
    setAvailability(airtime);
    airtime["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);
    payload.clear();
    length = serializeJson(airtime, payload);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "tx_airtime/config").c_str(),
                       0, true, payload.c_str(), length);
}

static void publishJson(const char *topic, const JsonDocument &doc) {
    std::string payload;
    const size_t length = serializeJson(doc, payload);
    mqttClient.publish(topic, 0, true, payload.c_str(), length);
}

void publishDiscoveredDevices() {
    if (!mqttClient.connected()) return;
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

void publishRemoteEvent(const std::string &id, const char *button) {
    if (!mqttClient.connected()) return;
    JsonDocument doc;
    doc["event_type"] = button;
    std::string payload;
    const size_t length = serializeJson(doc, payload);
    mqttClient.publish(remoteEventTopic(id).c_str(), 0, false, payload.c_str(), length);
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

    for (const char *key : {"travel_time", "travel_time_down"}) {
        const std::string t = mqttDiscoveryTopic() + "/number/" + haId(id) + "_" + key + "/config";
        mqttClient.publish(t.c_str(), 0, true, "", 0);
    }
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

    // State of the update entity. Without a successful check there is no latest_version, and
    // release_summary says why (for example: no release published yet).
    JsonDocument updateDoc;
    updateDoc["installed_version"] = info.version;
    if (!info.latestVersion.empty()) updateDoc["latest_version"] = info.latestVersion;
    updateDoc["title"] = GATEWAY_NAME " firmware";
    if (!info.releaseUrl.empty()) updateDoc["release_url"] = info.releaseUrl;
    if (!info.error.empty()) updateDoc["release_summary"] = info.error;
    std::string updatePayload;
    size_t updateLen = serializeJson(updateDoc, updatePayload);
    mqttClient.publish(FIRMWARE_UPDATE_TOPIC, 0, true, updatePayload.c_str(), updateLen);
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
    publishRadioDiagnosticsDiscovery();
    publishBatteryDiscovery();
    const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
    for (const auto &r : remotes) {
        std::string id = bytesToHexString(r.node, sizeof(r.node));
        std::string name = r.name.empty() ? r.description : r.name;
        publishBlindDiscovery({id, name, r.deviceClass, r.area, r.travelTime, r.travelTimeDown});
        const float position = r.positionTracker.getPosition();
        publishCoverPosition(id, position);
        publishCoverState(id, position >= 99.5f ? "OPEN" :
                              (position <= 0.5f ? "CLOSE" : "STOP"));
        vTaskDelay(pdMS_TO_TICKS(200)); // throttle per device
    }
    const auto physicalRemotes = IOHC::iohcRemoteMap::getInstance()->getEntries();  // copy
    for (const auto &e : physicalRemotes) {
        publishRemoteDiscovery(bytesToHexString(e.node, sizeof(e.node)), e.name);
        vTaskDelay(pdMS_TO_TICKS(50));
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

// MQTT task only: starts a connection with the active settings.
static void connectNow() {
    if (mqttClient.connected() || mqttStatus == ConnState::Connecting) {
        return;  // Avoid parallel connection attempts
    }
    if (WiFi.status() != WL_CONNECTED) {
        logInfo("WiFi not connected, skipping MQTT connection");
        return;
    }
    if (s_activeServer.empty()) {
        logWarning("MQTT server not configured");
        return;
    }
    s_lastMqttConnectAttemptMs = millis();
    logInfo("Connecting to MQTT at %s:%u...", s_activeServer.c_str(), static_cast<unsigned>(s_activePort));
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
    logInfo("Connected to MQTT at %s:%u", s_activeServer.c_str(), static_cast<unsigned>(s_activePort));
    mqttStatus = ConnState::Connected;
    updateDisplayStatus();


    mqttClient.subscribe(MQTT_PREFIX "+/set", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/position/set", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/pair", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/add", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/remove", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/travel_time/set", 0);
    mqttClient.subscribe(MQTT_PREFIX "+/travel_time_down/set", 0);
    mqttClient.subscribe(homeAssistantStatusTopic().c_str(), 0);
    mqttClient.subscribe(SCAN_2W_TOPIC, 0);


    // Important: discovery/subscribes/heartbeat now go through the worker task
    handleMqttConnect();
}

void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
    logWarning("Disconnected from MQTT (reason %u)", static_cast<unsigned>(reason));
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
                publishUnknownDevices();
                publishTxAirtime();
                publishBattery();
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
    // haven-io: the state is the button or the command only (a state is limited to 255
    // characters, the whole frame could be longer); the frame stays in the attributes.
    configDoc["value_template"] = "{{ value_json.action | default(value_json.cmd) }}";
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:radio";
    // haven-io: a state change on every frame fills the Home Assistant database, and the
    // "IOHC Radio Log" event entity gives the same: enabled by hand when needed.
    configDoc["enabled_by_default"] = false;
    setAvailability(configDoc);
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
    doc["entity_category"] = "diagnostic";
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
    configDoc["state_class"] = "measurement";  // haven-io: long-term statistics (graphs)
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:memory";
    setAvailability(configDoc);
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
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:ip-network";
    setAvailability(configDoc);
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
    configDoc["unit_of_measurement"] = "dBm"; // required by the signal_strength device class
    configDoc["device_class"] = "signal_strength";
    configDoc["state_class"] = "measurement";  // haven-io: long-term statistics (graphs)
    configDoc["entity_category"] = "diagnostic";
    configDoc["icon"] = "mdi:wifi";
    setAvailability(configDoc);
    configDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string cfg;
    size_t cfgLen = serializeJson(configDoc, cfg);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "wifi_rssi/config").c_str(),
                       0, true, cfg.c_str(), cfgLen);
}

// haven-io: battery of the boards that measure it. One JSON state, three entities: level (%),
// "battery low" (under LOW_BATTERY_PERCENT, on battery only) and "external power" (USB),
// for example to be warned of a power cut. Nothing is published while no battery is connected.
#if defined(BATTERY_ADC_PIN)
static void publishBatteryEntity(const char *component, const char *key, const char *name,
                                 const char *deviceClass, const char *valueTemplate) {
    JsonDocument configDoc;
    configDoc["name"] = name;
    configDoc["state_topic"] = BATTERY_TOPIC;
    configDoc["value_template"] = valueTemplate;
    configDoc["unique_id"] = std::string(MQTT_ID_PREFIX) + key;
    configDoc["device_class"] = deviceClass;
    if (strcmp(component, "sensor") == 0) {
        configDoc["unit_of_measurement"] = "%";
        configDoc["state_class"] = "measurement";
        configDoc["json_attributes_topic"] = BATTERY_TOPIC;  // voltage, power saving
    }
    configDoc["entity_category"] = "diagnostic";
    setAvailability(configDoc);
    configDoc["device"] = createDeviceObject(GATEWAY_ID, GATEWAY_NAME);

    std::string cfg;
    size_t cfgLen = serializeJson(configDoc, cfg);
    mqttClient.publish((mqttDiscoveryTopic() + "/" + component + "/" MQTT_ID_PREFIX + key + "/config").c_str(),
                       0, true, cfg.c_str(), cfgLen);
}

static void publishBatteryDiscovery() {
    publishBatteryEntity("sensor", "battery", "Battery", "battery", "{{ value_json.percent }}");
    publishBatteryEntity("binary_sensor", "battery_low", "Battery Low", "battery",
                         "{{ 'ON' if value_json.low else 'OFF' }}");
    publishBatteryEntity("binary_sensor", "external_power", "External Power", "power",
                         "{{ 'ON' if value_json.external_power else 'OFF' }}");
}

static void publishBattery() {
    const BatteryStatus battery = getBatteryStatus();
    if (!battery.measured || !battery.present) return;
    JsonDocument doc;
    doc["percent"] = battery.percent;
    doc["voltage"] = battery.millivolts / 1000.0;
    doc["low"] = batteryLow(battery, LOW_BATTERY_PERCENT);
    doc["external_power"] = !runsOnBattery(battery);
    doc["power_saving"] = isPowerSaveActive();
    publishJson(BATTERY_TOPIC, doc);
}
#else
static void publishBatteryDiscovery() {}
static void publishBattery() {}
#endif

void onMqttMessage(char *topic, char *payload, AsyncMqttClientMessageProperties properties,
                   size_t len, size_t index, size_t total) {
    if (!topic || !payload || len == 0) return;

    // haven-io (audit C5): every command payload is a short text ("open", "42"...).
    // A message cut into several parts or longer than that is refused, and the
    // payload is copied on the heap (before: array on the stack sized by the network).
    if (index != 0 || len != total || total > MQTT_MAX_COMMAND_PAYLOAD) {
        logWarning("MQTT: message on %s ignored (%u bytes)", topic, static_cast<unsigned>(total));
        return;
    }

    std::string topicStr(topic);
    std::string payloadStr(payload, len);
    logInfo("Received MQTT %s %s", topic, payloadStr.c_str());

    // Home Assistant restarted (or its MQTT broker lost the retained messages): announce
    // the entities and states again. Not a command: nothing to clear.
    if (topicStr == homeAssistantStatusTopic()) {
        if (payloadStr == "online") handleMqttConnect();
        return;
    }
    // haven-io (security note F1): a command kept by the broker was sent while the gateway was
    // away: too late to run it (a blind or a gate moving in the middle of the night). It is
    // only removed from the broker.
    if (properties.retain) {
        logWarning("MQTT: old command on %s ignored (kept by the broker)", topic);
        mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
        return;
    }
    // "Scan 2W" button: same command as the console (refused over the radio send time limit).
    if (topicStr == SCAN_2W_TOPIC) {
        Tokens command{"discovery"};
        Cmd::execute(command);
        return;
    }

    // haven-io (audit, quality): one parser for every blind topic, havenio/<id>/<action>
    // (before: 7 nearly identical blocks, each with its own search of the blind).
    std::string id;
    std::string action;
    if (!parseBlindTopic(topicStr, MQTT_PREFIX, id, action)) {
        logWarning("MQTT: topic not handled: %s", topic);
        return;
    }
    auto *blinds = IOHC::iohcRemote1W::getInstance();
    const std::string description = blinds->descriptionOf(id);
    if (description.empty()) {
        logWarning("MQTT: unknown device %s", id.c_str());
        return;
    }

    // Same arguments as the console: <command> <blind> [value].
    auto run = [&](IOHC::RemoteButton button, const char *name, const std::string &value = "") {
        Tokens t{name, description};
        if (!value.empty()) t.push_back(value);
        blinds->cmd(button, &t);
    };

    if (action == "travel_time/set" || action == "travel_time_down/set") {
        // One of the two times changes, the other one is kept (setTravelTime publishes both).
        const uint32_t seconds = strtoul(payloadStr.c_str(), nullptr, 10);
        const auto list = blinds->getRemotes();
        auto blind = std::find_if(list.begin(), list.end(), [&](const IOHC::iohcRemote1W::remote &r) {
            return r.description == description;
        });
        if (seconds > 0 && blind != list.end()) {
            const bool closing = action == "travel_time_down/set";
            blinds->setTravelTime(description, closing ? blind->travelTime : seconds,
                                  closing ? seconds : blind->travelTimeDown);
        }
    } else if (action == "position/set") {
        // Home Assistant: 100 = open; "absolute" counts the other way (0 = open).
        const int openVal = std::clamp(atoi(payloadStr.c_str()), 0, 100);
        run(IOHC::RemoteButton::Absolute, "absolute", std::to_string(100 - openVal));
    } else if (action == "set") {
        std::transform(payloadStr.begin(), payloadStr.end(), payloadStr.begin(), ::tolower);
        if (payloadStr == "open") run(IOHC::RemoteButton::Open, "open");
        else if (payloadStr == "close") run(IOHC::RemoteButton::Close, "close");
        else if (payloadStr == "stop") run(IOHC::RemoteButton::Stop, "stop");
        else if (payloadStr == "vent") run(IOHC::RemoteButton::Vent, "vent");
        else if (payloadStr == "force") run(IOHC::RemoteButton::ForceOpen, "force");
        else logWarning("MQTT: unknown command %s", payloadStr.c_str());
    } else if (action == "pair") {
        run(IOHC::RemoteButton::Pair, "pair");
    } else if (action == "add") {
        run(IOHC::RemoteButton::Add, "add");
    } else if (action == "remove") {
        run(IOHC::RemoteButton::Remove, "remove");
    } else {
        logWarning("MQTT: topic not handled: %s", topic);
        return;
    }
    // Clear a command sent as retained by another client, so that the broker does not keep it.
    mqttClient.publish(topicStr.c_str(), 0, true, "", 0);
}
#endif // MQTT
