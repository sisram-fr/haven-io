// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: Home Assistant discovery messages (moved from network/mqtt.cpp, same messages).
#include "network/ha_discovery.h"
#include "network/mqtt_topic.h"
#include "user_config.h"
#include <ArduinoJson.h>
#include <utility>

namespace {

constexpr char GATEWAY_ID[] = MQTT_ID_PREFIX "gateway";

// A blind's ID is its radio address (6 characters): it is prefixed for Home Assistant.
std::string haId(const std::string &id) { return MQTT_ID_PREFIX + id; }
std::string remoteHaId(const std::string &id) { return MQTT_ID_PREFIX "remote_" + id; }

// Every entity is "unavailable" in Home Assistant when the board is gone (last will
// "offline" on AVAILABILITY_TOPIC), instead of showing its last value.
void setAvailability(JsonDocument &doc) { doc["availability_topic"] = AVAILABILITY_TOPIC; }

// The gateway's device card: firmware, board, web page link and MAC address.
void setGatewayDevice(JsonDocument &doc, const GatewayIdentity &gateway) {
    JsonObject device = doc["device"].to<JsonObject>();
    device["identifiers"] = GATEWAY_ID;
    device["name"] = GATEWAY_NAME;
    device["manufacturer"] = "sqidram";
    device["model"] = "Haven-io (ESP32 + SX1276)";
    device["sw_version"] = gateway.firmwareVersion;
    device["hw_version"] = gateway.board;
    device["configuration_url"] = "http://" + gateway.ipAddress;
    JsonArray mac = device["connections"].to<JsonArray>().add<JsonArray>();
    mac.add("mac");
    mac.add(gateway.macAddress);
}

// A blind goes through the gateway and suggests its room (used by Home Assistant only when
// it creates the device).
void setBlindDevice(JsonDocument &doc, const BlindDiscovery &blind) {
    JsonObject device = doc["device"].to<JsonObject>();
    device["identifiers"] = haId(blind.id);
    device["name"] = blind.name;
    device["manufacturer"] = "io-homecontrol";
    device["model"] = "1W blind";
    device["via_device"] = GATEWAY_ID;
    if (!blind.area.empty()) device["suggested_area"] = blind.area;
}

std::string toJson(const JsonDocument &doc) {
    std::string json;
    serializeJson(doc, json);
    return json;
}

}  // namespace

HaDiscovery::HaDiscovery(MqttPublisher &out, std::string discoveryPrefix, GatewayIdentity gateway)
    : out_(out), prefix_(std::move(discoveryPrefix)), gateway_(std::move(gateway)) {}

std::string HaDiscovery::configTopic(const std::string &component, const std::string &objectId) const {
    return prefix_ + "/" + component + "/" + objectId + "/config";
}

void HaDiscovery::publishConfig(const std::string &component, const std::string &objectId,
                                const std::string &json) {
    out_.publish(configTopic(component, objectId), json, true);
}

// ---- Gateway ----

void HaDiscovery::publishGateway() {
    publishGatewaySensor("free_mem", "Free Memory", FREE_MEM_TOPIC, "mdi:memory", "B", "data_size");
    publishGatewaySensor("ip", "IP Address", IP_ADDRESS_TOPIC, "mdi:ip-network", nullptr, nullptr);
    // dBm: the unit required by the signal_strength device class
    publishGatewaySensor("wifi_rssi", "WiFi RSSI", WIFI_STRENGTH_TOPIC, "mdi:wifi", "dBm", "signal_strength");
    publishFrameSensor();
    publishRadioLog();
    publishVersion();
    publishRadioDiagnostics();
    if (gateway_.hasBattery) publishBattery();
}

// A diagnostic sensor of the gateway. With a unit, it is a measurement (long-term statistics).
void HaDiscovery::publishGatewaySensor(const char *objectId, const char *name, const char *stateTopic,
                                       const char *icon, const char *unit, const char *deviceClass) {
    JsonDocument doc;
    doc["name"] = name;
    doc["state_topic"] = stateTopic;
    doc["unique_id"] = std::string(MQTT_ID_PREFIX) + objectId;
    if (unit) {
        doc["unit_of_measurement"] = unit;
        doc["state_class"] = "measurement";
    }
    if (deviceClass) doc["device_class"] = deviceClass;
    doc["entity_category"] = "diagnostic";
    doc["icon"] = icon;
    setAvailability(doc);
    setGatewayDevice(doc, gateway_);
    publishConfig("sensor", std::string(MQTT_ID_PREFIX) + objectId, toJson(doc));
}

void HaDiscovery::publishVersion() {
    JsonDocument version;
    version["name"] = "Firmware Version";
    version["unique_id"] = MQTT_ID_PREFIX "version";
    version["state_topic"] = VERSION_TOPIC;
    version["json_attributes_topic"] = VERSION_ATTRIBUTES_TOPIC;
    setAvailability(version);
    version["entity_category"] = "diagnostic";
    version["icon"] = "mdi:source-branch";
    setGatewayDevice(version, gateway_);
    publishConfig("sensor", MQTT_ID_PREFIX "version", toJson(version));

    // One "update" entity: installed version, latest release, link. No command_topic: the
    // board is updated from its web page or over USB, not from Home Assistant.
    JsonDocument update;
    update["name"] = "Firmware";
    update["unique_id"] = MQTT_ID_PREFIX "firmware_update";
    update["state_topic"] = FIRMWARE_UPDATE_TOPIC;
    setAvailability(update);
    update["device_class"] = "firmware";
    update["entity_category"] = "config";
    setGatewayDevice(update, gateway_);
    publishConfig("update", MQTT_ID_PREFIX "firmware_update", toJson(update));

    // The 2 entities and 4 topics of the builds before 0.1.0, replaced by the update entity:
    // an empty retained message removes them from the broker and from Home Assistant.
    out_.clearRetained(configTopic("sensor", MQTT_ID_PREFIX "latest_version"));
    out_.clearRetained(configTopic("binary_sensor", MQTT_ID_PREFIX "update_available"));
    for (const char *oldTopic : {MQTT_PREFIX "info/version/latest", MQTT_PREFIX "info/version/check_completed",
                                 MQTT_PREFIX "info/version/check_ok", MQTT_PREFIX "info/version/update_available"}) {
        out_.clearRetained(oldTopic);
    }
}

// A gateway sensor whose state is "count" in a JSON message, the rest in its attributes.
void HaDiscovery::publishListSensor(const char *key, const char *name, const char *topic, const char *icon) {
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
    setGatewayDevice(doc, gateway_);
    publishConfig("sensor", std::string(MQTT_ID_PREFIX) + key, toJson(doc));
}

// Radio diagnostics: "Scan 2W" button, discovered and unknown devices, radio send time.
void HaDiscovery::publishRadioDiagnostics() {
    JsonDocument button;
    button["name"] = "Scan 2W";
    button["unique_id"] = MQTT_ID_PREFIX "scan_2w";
    button["command_topic"] = SCAN_2W_TOPIC;
    button["entity_category"] = "config";
    button["icon"] = "mdi:radar";
    setAvailability(button);
    setGatewayDevice(button, gateway_);
    publishConfig("button", MQTT_ID_PREFIX "scan_2w", toJson(button));

    publishListSensor("discovered", "Discovered devices", DISCOVERED_TOPIC, "mdi:access-point-network");
    publishListSensor("unknown_devices", "Unknown devices", UNKNOWN_DEVICES_TOPIC, "mdi:help-network");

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
    setGatewayDevice(airtime, gateway_);
    publishConfig("sensor", MQTT_ID_PREFIX "tx_airtime", toJson(airtime));
}

void HaDiscovery::publishFrameSensor() {
    const std::string stateTopic = frameStateTopic(prefix_);
    JsonDocument doc;
    doc["name"] = "IOHC Frame";
    doc["state_topic"] = stateTopic;
    doc["unique_id"] = MQTT_ID_PREFIX "frame";
    doc["json_attributes_topic"] = stateTopic;
    // The state is the button or the command only (a state is limited to 255 characters, the
    // whole frame could be longer); the frame stays in the attributes.
    doc["value_template"] = "{{ value_json.action | default(value_json.cmd) }}";
    doc["entity_category"] = "diagnostic";
    doc["icon"] = "mdi:radio";
    // A state change on every frame fills the Home Assistant database, and the "IOHC Radio
    // Log" event entity gives the same: enabled by hand when needed.
    doc["enabled_by_default"] = false;
    setAvailability(doc);
    setGatewayDevice(doc, gateway_);
    publishConfig("sensor", MQTT_ID_PREFIX "frame", toJson(doc));
}

// Each radio frame received or sent, as an event (from djbenbe, commit c527334).
void HaDiscovery::publishRadioLog() {
    JsonDocument doc;
    doc["name"] = "IOHC Radio Log";
    doc["unique_id"] = MQTT_ID_PREFIX "radio_log";
    doc["state_topic"] = RADIO_LOG_TOPIC;
    JsonArray eventTypes = doc["event_types"].to<JsonArray>();
    for (const char *type : {"1w_rx", "1w_tx", "2w_rx", "2w_tx"}) eventTypes.add(type);
    setAvailability(doc);
    doc["payload_available"] = "online";
    doc["payload_not_available"] = "offline";
    doc["icon"] = "mdi:radio-tower";
    doc["entity_category"] = "diagnostic";
    setGatewayDevice(doc, gateway_);
    publishConfig("event", MQTT_ID_PREFIX "radio_log", toJson(doc));
}

// Battery of the boards that measure it. One JSON state, three entities: level (%), "battery
// low" (on battery only) and "external power" (USB), for example to be warned of a power cut.
void HaDiscovery::publishBattery() {
    struct Entity { const char *component, *key, *name, *deviceClass, *valueTemplate; };
    static constexpr Entity entities[] = {
        {"sensor", "battery", "Battery", "battery", "{{ value_json.percent }}"},
        {"binary_sensor", "battery_low", "Battery Low", "battery", "{{ 'ON' if value_json.low else 'OFF' }}"},
        {"binary_sensor", "external_power", "External Power", "power",
         "{{ 'ON' if value_json.external_power else 'OFF' }}"},
    };
    for (const Entity &e : entities) {
        const bool isSensor = std::string(e.component) == "sensor";
        JsonDocument doc;
        doc["name"] = e.name;
        doc["state_topic"] = BATTERY_TOPIC;
        doc["value_template"] = e.valueTemplate;
        doc["unique_id"] = std::string(MQTT_ID_PREFIX) + e.key;
        doc["device_class"] = e.deviceClass;
        if (isSensor) {
            doc["unit_of_measurement"] = "%";
            doc["state_class"] = "measurement";
            doc["json_attributes_topic"] = BATTERY_TOPIC;  // voltage, power saving
        }
        doc["entity_category"] = "diagnostic";
        setAvailability(doc);
        setGatewayDevice(doc, gateway_);
        publishConfig(e.component, std::string(MQTT_ID_PREFIX) + e.key, toJson(doc));
    }
}

// ---- Blinds ----

// Home Assistant puts the device name (the blind) in front of the entity name: the entities
// of a blind are named without it ("Pair", not "Volet Salon pair"), and the blind itself has
// no name of its own (null). Their unique_id, so their entity_id, do not change.
void HaDiscovery::publishBlind(const BlindDiscovery &blind) {
    const std::string &id = blind.id;
    JsonDocument doc;
    doc["name"] = nullptr;  // main entity of the device: shown with the blind's name only
    doc["unique_id"] = haId(id);
    doc["command_topic"] = blindTopic(id, "set");
    doc["state_topic"] = blindTopic(id, "state");
    doc["position_topic"] = blindTopic(id, "position");
    doc["set_position_topic"] = blindTopic(id, "position/set");
    setAvailability(doc);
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
    doc["device_class"] = blind.deviceClass;
    doc["optimistic"] = false;
    // Security note F1: commands are not kept by the broker. A kept command was run when the
    // gateway came back (after a Wi-Fi cut or a power cut), maybe hours later.
    doc["retain"] = false;
    doc["qos"] = 0;
    setBlindDevice(doc, blind);
    publishConfig("cover", haId(id), toJson(doc));

    publishButton(blind, "pair", "Pair", true);
    publishButton(blind, "add", "Add", true);
    // Unpairs the blind: hidden until enabled in Home Assistant, so it is not pressed by mistake.
    publishButton(blind, "remove", "Remove", false);
    publishTravelTime(blind, "travel_time", "Opening time", blind.travelTime);
    publishTravelTime(blind, "travel_time_down", "Closing time", blind.travelTimeDown);
}

void HaDiscovery::publishButton(const BlindDiscovery &blind, const char *action, const char *label,
                                bool enabledByDefault) {
    JsonDocument doc;
    doc["name"] = label;
    doc["entity_category"] = "config";  // a setting, not an everyday control of the blind
    if (!enabledByDefault) doc["enabled_by_default"] = false;
    doc["unique_id"] = haId(blind.id) + "_" + action;
    doc["command_topic"] = blindTopic(blind.id, action);
    setAvailability(doc);
    setBlindDevice(doc, blind);
    publishConfig("button", haId(blind.id) + "_" + action, toJson(doc));
}

// A travel time number: "travel_time" (opening, ID kept from before) or "travel_time_down".
void HaDiscovery::publishTravelTime(const BlindDiscovery &blind, const char *key, const char *label,
                                    uint32_t seconds) {
    JsonDocument doc;
    doc["name"] = label;
    doc["entity_category"] = "config";
    doc["device_class"] = "duration";
    doc["unique_id"] = haId(blind.id) + "_" + key;
    doc["command_topic"] = blindTopic(blind.id, std::string(key) + "/set");
    doc["state_topic"] = blindTopic(blind.id, key);
    doc["unit_of_measurement"] = "s";
    doc["min"] = 0;
    doc["max"] = 60;
    doc["step"] = 1;
    setAvailability(doc);
    setBlindDevice(doc, blind);
    publishConfig("number", haId(blind.id) + "_" + key, toJson(doc));
    out_.publish(blindTopic(blind.id, key), std::to_string(seconds), true);  // current value
}

void HaDiscovery::removeBlind(const std::string &id) {
    out_.clearRetained(configTopic("cover", haId(id)));
    for (const char *action : {"pair", "add", "remove"}) {
        out_.clearRetained(configTopic("button", haId(id) + "_" + action));
    }
    for (const char *key : {"travel_time", "travel_time_down"}) {
        out_.clearRetained(configTopic("number", haId(id) + "_" + key));
        out_.clearRetained(blindTopic(id, key));  // its retained value
    }
}

// ---- Physical remotes (RemoteMap.json) ----

void HaDiscovery::publishRemote(const std::string &id, const std::string &name) {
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
    publishConfig("event", remoteHaId(id), toJson(doc));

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
    publishConfig("sensor", remoteHaId(id) + "_rssi", toJson(signal));
}

void HaDiscovery::removeRemote(const std::string &id) {
    out_.clearRetained(configTopic("event", remoteHaId(id)));
    out_.clearRetained(configTopic("sensor", remoteHaId(id) + "_rssi"));
    out_.clearRetained(remoteSignalTopic(id));
}
