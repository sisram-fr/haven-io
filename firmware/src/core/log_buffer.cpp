// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io : verrou contre les écritures simultanées
// (repris de djbenbe/miopen.io, commit 4655381).
#include <deque>
#include <vector>
#include <Arduino.h>
#include "core/log_buffer.h"
#include "user_config.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#if defined(WEBSERVER)
#include "network/web_server.h"
#endif
#if defined(SYSLOG)
#include "network/syslog_client.h"
#endif

namespace {
    std::deque<String> logDeque;
    const size_t MAX_LOG_ENTRIES = 50;

    // Radio, Wi-Fi, MQTT et la page web peuvent écrire en même temps : sans verrou,
    // la file des messages peut être corrompue (crash). Créé au démarrage, avant les tâches.
    SemaphoreHandle_t logMutex = xSemaphoreCreateMutex();

#if defined(WEBSERVER)
    // Keeps the WS log stream from flooding: always let through the rare,
    // genuinely one-off events (boot/crash diagnostics), always drop
    // debug/verbose chatter, and rate-limit everything else - including
    // packet decode traces - to at most one broadcast per 50ms. Packet
    // traces always contain the literal string "1W"/"2W" as their protocol
    // marker, so they must NOT be in the always-allow bucket: during a
    // burst of real RF traffic every trace line matches, defeating the
    // rate limit entirely and flooding/crashing WS clients (confirmed via
    // direct WS capture: 14 messages in 0.3s during live traffic, followed
    // by a corrupted frame and a dropped connection).
    bool shouldBroadcastLog(const String &msg) {
        if (msg.length() == 0) {
            return false;
        }

        if (msg.indexOf("Boot reset reason") >= 0 ||
            msg.indexOf("Last crash marker") >= 0) {
            return true;
        }

        if (msg.startsWith("[D]") || msg.startsWith("[V]")) {
            return false;
        }

        if (msg.indexOf("TX: TX-RX DONE") >= 0 ||
            msg.indexOf("State:") >= 0) {
            return false;
        }

        static unsigned long lastBroadcastMs = 0;
        const unsigned long now = millis();
        if (now - lastBroadcastMs < 50) {
            return false;
        }
        lastBroadcastMs = now;
        return true;
    }
#endif
}

void addLogMessage(const String &msg) {
    if (!logMutex || xSemaphoreTake(logMutex, portMAX_DELAY) != pdTRUE) {
        Serial.println(msg);
        return;
    }
    if (logDeque.size() >= MAX_LOG_ENTRIES) {
        logDeque.pop_front();
    }
    logDeque.push_back(msg);
#if defined(WEBSERVER)
    const bool broadcast = shouldBroadcastLog(msg);
#endif
    xSemaphoreGive(logMutex);

    // Les envois vers l'extérieur restent hors du verrou : ils peuvent eux-mêmes journaliser.
#if defined(WEBSERVER)
    if (broadcast) {
        broadcastLog(msg);
    }
#endif
#if defined(SYSLOG)
    sendSyslog(msg);
#endif
}

std::vector<String> getLogMessages() {
    if (!logMutex || xSemaphoreTake(logMutex, portMAX_DELAY) != pdTRUE) {
        return {};
    }
    std::vector<String> logs(logDeque.begin(), logDeque.end());
    xSemaphoreGive(logMutex);
    return logs;
}
