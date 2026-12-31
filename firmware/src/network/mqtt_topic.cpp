// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// Modified by sqidram (2026) for Haven-io: topics of the blinds, the remotes and Home Assistant.
#include "network/mqtt_topic.h"

std::string blindTopic(const std::string &id, const std::string &suffix) {
    return MQTT_PREFIX + id + "/" + suffix;
}

std::string remoteEventTopic(const std::string &id) { return MQTT_PREFIX "remote/" + id + "/event"; }

std::string remoteSignalTopic(const std::string &id) { return MQTT_PREFIX "remote/" + id + "/rssi"; }

std::string homeAssistantStatusTopic(const std::string &discoveryPrefix) {
    return discoveryPrefix + "/status";
}

std::string frameStateTopic(const std::string &discoveryPrefix) {
    return discoveryPrefix + "/sensor/" MQTT_ID_PREFIX "frame/state";
}

bool parseBlindTopic(const std::string &topic, const std::string &prefix,
                     std::string &id, std::string &action) {
    if (topic.size() <= prefix.size() || topic.compare(0, prefix.size(), prefix) != 0) return false;
    const size_t slash = topic.find('/', prefix.size());
    if (slash == std::string::npos || slash == prefix.size() || slash + 1 >= topic.size()) return false;
    id = topic.substr(prefix.size(), slash - prefix.size());
    action = topic.substr(slash + 1);
    return true;
}
