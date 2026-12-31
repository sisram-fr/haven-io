// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: what the firmware needs to send an MQTT message, and nothing more. The real
// connection (network/mqtt_connection) implements it; the unit tests give a fake one that
// records the messages, so the Home Assistant discovery is checked on a PC.
#ifndef MQTT_PUBLISHER_H
#define MQTT_PUBLISHER_H

#include <cstdint>
#include <string>
#include <string_view>

class MqttPublisher {
public:
    enum class Qos : uint8_t { AtMostOnce = 0, AtLeastOnce = 1 };

    // False when the message was not queued (not connected, or not enough memory).
    bool publish(const std::string &topic, std::string_view payload, bool retain) {
        return send(topic, payload, retain, Qos::AtMostOnce);
    }
    bool publish(const std::string &topic, std::string_view payload, bool retain, Qos qos) {
        return send(topic, payload, retain, qos);
    }
    // An empty retained message: the broker forgets the topic (and Home Assistant the entity).
    bool clearRetained(const std::string &topic) { return send(topic, {}, true, Qos::AtMostOnce); }

protected:
    MqttPublisher() = default;
    ~MqttPublisher() = default;  // never deleted through this interface
    MqttPublisher(const MqttPublisher &) = delete;
    MqttPublisher &operator=(const MqttPublisher &) = delete;

private:
    virtual bool send(const std::string &topic, std::string_view payload, bool retain, Qos qos) = 0;
};

#endif // MQTT_PUBLISHER_H
