// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: the connection to the MQTT broker. The only file that knows the MQTT library
// (espMqttClient): the rest of the firmware sees this class, so changing the library again
// touches nothing else (before: AsyncMqttClient was used directly in 5 files).
//
// Threads: the handlers run in the network task (AsyncTCP). publish(), subscribe() and
// connected() can be called from any task (the library has its own lock); begin(),
// configure(), connect() and disconnect() only from the MQTT task (network/mqtt.cpp).
#ifndef MQTT_CONNECTION_H
#define MQTT_CONNECTION_H

#include "network/mqtt_publisher.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

struct MqttEndpoint {
    std::string server;
    uint16_t port = 0;
    std::string user;
    std::string password;
    std::string clientId;
};

// A received message, or one part of it: a long message can arrive in several parts.
struct MqttMessage {
    const char *topic;
    std::string_view payload;  // this part
    size_t offset;             // where this part starts in the whole message
    size_t total;              // size of the whole message
    bool retained;             // kept by the broker (sent before we subscribed)
    bool whole() const { return offset == 0 && payload.size() == total; }
};

class MqttConnection final : public MqttPublisher {
public:
    struct Handlers {
        void (*connected)();
        void (*disconnected)(const char *reason);
        void (*message)(const MqttMessage &message);
    };

    static MqttConnection &getInstance();

    // Once, before the first connection: the last will (retained, sent by the broker when
    // the gateway disappears) and the handlers. The texts must live as long as the program.
    void begin(const char *willTopic, const char *willPayload, const Handlers &handlers);
    // Only while disconnected(): the library keeps pointers to the copies kept here.
    void configure(const MqttEndpoint &endpoint);
    const MqttEndpoint &endpoint() const { return active_; }
    bool connect();
    void disconnect(bool force);  // force: close the socket at once, even while connecting
    bool connected() const;
    bool disconnected() const;   // fully closed: settings can be changed
    bool subscribe(const char *topic);  // QoS 0
    // Waits until at most maxQueued messages remain to be sent (a burst of Home Assistant
    // discovery messages must not fill the memory). False on timeout or disconnection.
    // Never from a handler: the network task would wait for itself.
    bool waitForQueueBelow(size_t maxQueued, uint32_t timeoutMs);

private:
    MqttConnection() = default;
    bool send(const std::string &topic, std::string_view payload, bool retain, Qos qos) override;
    void reportRefused();

    MqttEndpoint active_;
    std::atomic<uint32_t> refused_{0};       // messages refused while connected (memory)
    std::atomic<uint32_t> lastRefusalLogMs_{0};
};

#endif // MQTT_CONNECTION_H
