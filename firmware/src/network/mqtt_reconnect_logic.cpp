// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
#include "network/mqtt_reconnect_logic.h"

uint32_t mqttRetryDelayMs(uint32_t failures) {
    uint32_t delay = MQTT_RETRY_FIRST_MS;
    for (uint32_t i = 0; i < failures && delay < MQTT_RETRY_MAX_MS; ++i) delay *= 2;
    return delay < MQTT_RETRY_MAX_MS ? delay : MQTT_RETRY_MAX_MS;
}

MqttStep nextMqttStep(const MqttLinkView &link) {
    // New settings: the library keeps pointers to the old ones, so they change only once the
    // connection is fully closed.
    if (link.reconfigure) {
        if (link.closed) return MqttStep::ApplySettings;
        return link.disconnectSent ? MqttStep::Wait : MqttStep::Disconnect;
    }
    if (!link.closed || link.connecting || !link.wifiConnected || !link.serverConfigured) {
        return MqttStep::Wait;
    }
    if (link.connectRequested) return MqttStep::Connect;
    // Unsigned difference: still right when millis() wraps around (every 49 days).
    const bool retryDue = link.nowMs - link.lastAttemptMs >= mqttRetryDelayMs(link.failures);
    return retryDue ? MqttStep::Connect : MqttStep::Wait;
}
