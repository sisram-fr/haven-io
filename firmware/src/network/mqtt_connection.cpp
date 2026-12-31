// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: MQTT connection through espMqttClient (asynchronous version, on AsyncTCP like the
// web server: no extra task, nothing runs while nothing happens on the network).
#include "network/mqtt_connection.h"
#include "user_config.h"

#if defined(MQTT)

#include "core/log_buffer.h"
#include <Arduino.h>
#include <espMqttClientAsync.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr uint32_t REFUSAL_LOG_INTERVAL_MS = 30000;  // at most one warning every 30 s

espMqttClientAsync &client() {
    static espMqttClientAsync instance;  // created on first use, once FreeRTOS runs
    return instance;
}

MqttConnection::Handlers s_handlers{};

}  // namespace

MqttConnection &MqttConnection::getInstance() {
    static MqttConnection instance;
    return instance;
}

void MqttConnection::begin(const char *willTopic, const char *willPayload, const Handlers &handlers) {
    s_handlers = handlers;
    client().setWill(willTopic, 0, true, willPayload);
    client().onConnect([](bool /*sessionPresent*/) {
        if (s_handlers.connected) s_handlers.connected();
    });
    client().onDisconnect([](espMqttClientTypes::DisconnectReason reason) {
        if (s_handlers.disconnected) s_handlers.disconnected(espMqttClientTypes::disconnectReasonToString(reason));
    });
    client().onMessage([](const espMqttClientTypes::MessageProperties &properties, const char *topic,
                          const uint8_t *payload, size_t length, size_t index, size_t total) {
        if (!s_handlers.message || !topic) return;
        const MqttMessage message{topic,
                                  std::string_view(reinterpret_cast<const char *>(payload), payload ? length : 0),
                                  index, total, properties.retain};
        s_handlers.message(message);
    });
}

void MqttConnection::configure(const MqttEndpoint &endpoint) {
    active_ = endpoint;
    client().setClientId(active_.clientId.c_str());
    client().setCredentials(active_.user.empty() ? nullptr : active_.user.c_str(),
                            active_.password.empty() ? nullptr : active_.password.c_str());
    client().setServer(active_.server.c_str(), active_.port);
}

bool MqttConnection::connect() { return client().connect(); }

void MqttConnection::disconnect(bool force) { client().disconnect(force); }

bool MqttConnection::connected() const { return client().connected(); }

bool MqttConnection::disconnected() const { return client().disconnected(); }

bool MqttConnection::subscribe(const char *topic) { return client().subscribe(topic, 0) != 0; }

bool MqttConnection::waitForQueueBelow(size_t maxQueued, uint32_t timeoutMs) {
    const uint32_t start = millis();
    while (client().queueSize() > maxQueued) {
        if (!client().connected() || millis() - start >= timeoutMs) return false;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return true;
}

bool MqttConnection::send(const std::string &topic, std::string_view payload, bool retain, Qos qos) {
    // Refused at once while not connected (EMC_ALLOW_NOT_CONNECTED_PUBLISH=0): an old state
    // or command must not leave hours later, and the queue must not grow while offline.
    const uint16_t id = client().publish(topic.c_str(), static_cast<uint8_t>(qos), retain,
                                         reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    if (id != 0) return true;
    if (client().connected()) reportRefused();  // connected but refused: not enough memory
    return false;
}

void MqttConnection::reportRefused() {
    const uint32_t count = refused_.fetch_add(1) + 1;
    const uint32_t now = millis();
    if (count > 1 && now - lastRefusalLogMs_.load() < REFUSAL_LOG_INTERVAL_MS) return;
    lastRefusalLogMs_.store(now);
    logWarning("MQTT: %u messages not sent (largest free memory block %u bytes)",
               static_cast<unsigned>(count), static_cast<unsigned>(ESP.getMaxAllocHeap()));
}

#endif  // MQTT
