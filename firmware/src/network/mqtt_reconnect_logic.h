// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: when the MQTT task connects, disconnects or waits, decided without Arduino code
// (unit tested). The waiting time grows while the broker does not answer: 5 s, 10 s, 20 s,
// 40 s, then 60 s (before: always 5 s, so a stopped broker cost a connection attempt, with its
// memory, every 5 s for hours).
#ifndef MQTT_RECONNECT_LOGIC_H
#define MQTT_RECONNECT_LOGIC_H

#include <cstdint>

constexpr uint32_t MQTT_RETRY_FIRST_MS = 5000;
constexpr uint32_t MQTT_RETRY_MAX_MS = 60000;

// Waiting time before the next attempt, after `failures` failed attempts in a row.
uint32_t mqttRetryDelayMs(uint32_t failures);

struct MqttLinkView {
    bool closed;             // the connection is fully closed (settings can be changed)
    bool connecting;         // an attempt is running
    bool wifiConnected;
    bool serverConfigured;
    bool reconfigure;        // new settings are waiting
    bool disconnectSent;     // for those settings, the disconnection was already asked
    bool connectRequested;   // connect now (Wi-Fi just came back, new settings)
    uint32_t nowMs;
    uint32_t lastAttemptMs;
    uint32_t failures;       // failed attempts in a row
};

enum class MqttStep {
    Wait,           // nothing to do this turn
    Disconnect,     // new settings: close the old connection first
    ApplySettings,  // closed: give the new settings to the library, then connect
    Connect,
};

MqttStep nextMqttStep(const MqttLinkView &link);

#endif // MQTT_RECONNECT_LOGIC_H
