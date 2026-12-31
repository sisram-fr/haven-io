// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io (audit, quality): MQTT topic parsing, without Arduino code so that it is unit tested.
// Modified by sqidram (2026) for Haven-io: every topic name of the gateway in one place (they
// were spread over mqtt.cpp, main.cpp and remote_1w.cpp).
#ifndef MQTT_TOPIC_H
#define MQTT_TOPIC_H

#include "user_config.h"
#include <string>

// Start of all topics ("havenio/").
#define MQTT_PREFIX MQTT_BASE_TOPIC "/"

// Topics of the gateway. They are technical identifiers: Home Assistant entities point to
// them, so they never change once boards are installed.
inline constexpr char AVAILABILITY_TOPIC[] = MQTT_PREFIX "status";  // "online" / "offline" (last will)
inline constexpr char FREE_MEM_TOPIC[] = MQTT_PREFIX "info/free_mem";
inline constexpr char WIFI_STRENGTH_TOPIC[] = MQTT_PREFIX "info/wifi_rssi";
inline constexpr char IP_ADDRESS_TOPIC[] = MQTT_PREFIX "info/ip";
inline constexpr char SCAN_2W_TOPIC[] = MQTT_PREFIX "gateway/scan_2w";
inline constexpr char DISCOVERED_TOPIC[] = MQTT_PREFIX "info/discovered";
inline constexpr char UNKNOWN_DEVICES_TOPIC[] = MQTT_PREFIX "info/unknown_devices";
inline constexpr char TX_AIRTIME_TOPIC[] = MQTT_PREFIX "info/tx_airtime";
inline constexpr char RADIO_LOG_TOPIC[] = MQTT_PREFIX "log";
inline constexpr char FRAME_TOPIC[] = MQTT_PREFIX "Frame";
inline constexpr char VERSION_TOPIC[] = MQTT_PREFIX "info/version";
inline constexpr char VERSION_ATTRIBUTES_TOPIC[] = MQTT_PREFIX "info/version/attributes";
inline constexpr char FIRMWARE_UPDATE_TOPIC[] = MQTT_PREFIX "info/version/update";
inline constexpr char BATTERY_TOPIC[] = MQTT_PREFIX "info/battery";

// A topic of a blind: "havenio/<id>/<suffix>" (suffix "state", "position/set"...).
std::string blindTopic(const std::string &id, const std::string &suffix);
// A physical remote (RemoteMap.json): its button presses and the signal of the last one.
std::string remoteEventTopic(const std::string &id);
std::string remoteSignalTopic(const std::string &id);
// Under the Home Assistant discovery prefix ("homeassistant" by default).
std::string homeAssistantStatusTopic(const std::string &discoveryPrefix);  // "online" when HA starts
std::string frameStateTopic(const std::string &discoveryPrefix);           // state of the frame sensor

// Splits "<prefix><id>/<action>" (e.g. havenio/a1b2c3/position/set) into the blind address
// (id) and the rest (action, e.g. "position/set"). False if the topic has another shape.
bool parseBlindTopic(const std::string &topic, const std::string &prefix,
                     std::string &id, std::string &action);

#endif // MQTT_TOPIC_H
