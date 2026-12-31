// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: decoding of the MQTT commands (moved from network/mqtt.cpp, same rules).
#include "network/mqtt_command.h"
#include "network/mqtt_topic.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace {

using Action = MqttCommand::Action;
using Kind = MqttCommand::Kind;

// Payload of "havenio/<id>/set", in any case ("OPEN" from Home Assistant, "open" by hand).
Action buttonOf(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (text == "open") return Action::Open;
    if (text == "close") return Action::Close;
    if (text == "stop") return Action::Stop;
    if (text == "vent") return Action::Vent;
    if (text == "force") return Action::Force;
    return Action::None;
}

// A whole number and nothing else ("42", "-5"); false for "", "abc", "4x" (before: read as 0,
// so a broken position closed the blind).
bool parseNumber(const std::string &text, long &value) {
    if (text.empty()) return false;
    char *end = nullptr;
    value = std::strtol(text.c_str(), &end, 10);
    return end != nullptr && *end == '\0';
}

}  // namespace

MqttCommand decodeMqttCommand(const std::string &topic, std::string_view payload, size_t total,
                              bool whole, bool retained, const std::string &homeAssistantStatusTopic) {
    MqttCommand command;
    if (total == 0) {
        command.kind = Kind::Empty;
        return command;
    }
    // Security audit C5: every command is a short text ("open", "42"...). A message cut into
    // several parts or longer than that is refused.
    if (!whole || total > MQTT_MAX_COMMAND_PAYLOAD) {
        command.kind = Kind::Refused;
        return command;
    }
    const std::string text(payload);

    // Home Assistant restarted (or its broker lost the retained messages). Its "online" is
    // often retained: checked before the retained commands.
    if (topic == homeAssistantStatusTopic) {
        command.kind = text == "online" ? Kind::HomeAssistantOnline : Kind::HomeAssistantOther;
        return command;
    }
    // Security note F1: a command kept by the broker was sent while the gateway was away: too
    // late to run it (a blind or a gate moving in the middle of the night).
    if (retained) {
        command.kind = Kind::StaleRetained;
        return command;
    }
    if (topic == SCAN_2W_TOPIC) {
        command.kind = Kind::Scan2W;
        return command;
    }

    std::string action;
    if (!parseBlindTopic(topic, MQTT_PREFIX, command.blindId, action)) return command;

    command.kind = Kind::Blind;
    if (action == "set") {
        command.action = buttonOf(text);
    } else if (action == "position/set") {
        // Home Assistant: 100 = open; the radio counts the other way (0 = open).
        long open = 0;
        if (parseNumber(text, open)) {
            command.action = Action::Position;
            command.value = static_cast<uint32_t>(100 - std::clamp(open, 0L, 100L));
        }
    } else if (action == "travel_time/set" || action == "travel_time_down/set") {
        long seconds = 0;
        if (parseNumber(text, seconds) && seconds > 0) {
            command.action = action == "travel_time/set" ? Action::OpeningTime : Action::ClosingTime;
            command.value = static_cast<uint32_t>(seconds);
        }
    } else if (action == "pair") {
        command.action = Action::Pair;
    } else if (action == "add") {
        command.action = Action::Add;
    } else if (action == "remove") {
        command.action = Action::Remove;
    }
    if (command.action == Action::None) command.kind = Kind::Unknown;
    return command;
}
