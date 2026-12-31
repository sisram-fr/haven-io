// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: what a received MQTT message asks for, decided without Arduino code (unit tested).
// network/mqtt.cpp only carries out the result.
#ifndef MQTT_COMMAND_H
#define MQTT_COMMAND_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

constexpr size_t MQTT_MAX_COMMAND_PAYLOAD = 64;  // longest accepted command payload (bytes)

struct MqttCommand {
    enum class Kind {
        Empty,                // a cleared topic (our own clearing comes back): ignored
        Refused,              // in several parts or too long (security audit C5)
        HomeAssistantOnline,  // Home Assistant (re)started: publish everything again
        HomeAssistantOther,   // "offline": nothing to do
        StaleRetained,        // kept by the broker: too late to run it, only cleared (F1)
        Scan2W,               // "Scan 2W" button
        Blind,                // an order to a blind: see action
        Unknown,              // a topic or a payload we do not handle
    };
    enum class Action { None, Open, Close, Stop, Vent, Force, Position, Pair, Add, Remove,
                        OpeningTime, ClosingTime };

    Kind kind = Kind::Unknown;
    Action action = Action::None;
    std::string blindId;  // radio address from the topic
    uint32_t value = 0;   // Position: 0 = open... 100 = closed (radio scale); times: seconds
};

// topic and payload as received; whole: the message came in one part.
MqttCommand decodeMqttCommand(const std::string &topic, std::string_view payload, size_t total,
                              bool whole, bool retained, const std::string &homeAssistantStatusTopic);

#endif // MQTT_COMMAND_H
