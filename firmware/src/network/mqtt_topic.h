// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io (audit, quality): MQTT topic parsing, without Arduino code so that it is unit tested.
#ifndef MQTT_TOPIC_H
#define MQTT_TOPIC_H

#include <string>

// Splits "<prefix><id>/<action>" (e.g. havenio/a1b2c3/position/set) into the blind address
// (id) and the rest (action, e.g. "position/set"). False if the topic has another shape.
bool parseBlindTopic(const std::string &topic, const std::string &prefix,
                     std::string &id, std::string &action);

#endif // MQTT_TOPIC_H
