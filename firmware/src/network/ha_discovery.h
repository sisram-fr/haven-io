// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: Home Assistant MQTT discovery (the "config" messages that create the entities),
// moved out of network/mqtt.cpp. No Arduino code: everything the messages need is given, and
// they leave through an MqttPublisher, so the unit tests check them on a PC. The unique IDs
// and topics are technical identifiers: changing one makes Home Assistant create a new entity.
#ifndef HA_DISCOVERY_H
#define HA_DISCOVERY_H

#include "network/mqtt_publisher.h"
#include <cstdint>
#include <string>

// What Home Assistant needs to know about a blind.
struct BlindDiscovery {
    std::string id;           // radio address, 6 hex characters
    std::string name;
    std::string deviceClass;  // cover class: shutter, blind, window...
    std::string area;         // room, "" = none
    uint32_t travelTime;      // seconds to open
    uint32_t travelTimeDown;  // seconds to close
};

// The gateway as shown on its Home Assistant device card.
struct GatewayIdentity {
    std::string firmwareVersion;
    std::string board;
    std::string ipAddress;
    std::string macAddress;
    bool hasBattery;  // the board measures a battery: level, low battery, external power
};

class HaDiscovery {
public:
    HaDiscovery(MqttPublisher &out, std::string discoveryPrefix, GatewayIdentity gateway);

    // Every entity of the gateway: diagnostics, firmware update, radio log, Scan 2W button...
    void publishGateway();
    // A blind: its cover, its Pair / Add / Remove buttons and its two travel times.
    void publishBlind(const BlindDiscovery &blind);
    void removeBlind(const std::string &id);
    // A physical remote (RemoteMap.json): a device with a button event and a signal sensor.
    void publishRemote(const std::string &id, const std::string &name);
    void removeRemote(const std::string &id);

private:
    std::string configTopic(const std::string &component, const std::string &objectId) const;
    void publishConfig(const std::string &component, const std::string &objectId, const std::string &json);
    void publishVersion();
    void publishGatewaySensor(const char *objectId, const char *name, const char *stateTopic,
                              const char *icon, const char *unit, const char *deviceClass);
    void publishListSensor(const char *key, const char *name, const char *topic, const char *icon);
    void publishRadioDiagnostics();
    void publishFrameSensor();
    void publishRadioLog();
    void publishBattery();
    void publishButton(const BlindDiscovery &blind, const char *action, const char *label, bool enabledByDefault);
    void publishTravelTime(const BlindDiscovery &blind, const char *key, const char *label, uint32_t seconds);

    MqttPublisher &out_;
    std::string prefix_;
    GatewayIdentity gateway_;
};

#endif // HA_DISCOVERY_H
