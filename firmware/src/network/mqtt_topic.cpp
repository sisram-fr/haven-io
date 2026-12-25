// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
#include "network/mqtt_topic.h"

bool parseBlindTopic(const std::string &topic, const std::string &prefix,
                     std::string &id, std::string &action) {
    if (topic.size() <= prefix.size() || topic.compare(0, prefix.size(), prefix) != 0) return false;
    const size_t slash = topic.find('/', prefix.size());
    if (slash == std::string::npos || slash == prefix.size() || slash + 1 >= topic.size()) return false;
    id = topic.substr(prefix.size(), slash - prefix.size());
    action = topic.substr(slash + 1);
    return true;
}
