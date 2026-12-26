// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: lock against simultaneous writes
// (from djbenbe/miopen.io, commit 4655381).
// Modified by sqidram (2026) for Haven-io (audit, architecture): log functions with a level; web filter by level instead of words.
// Modified by sqidram (2026) for Haven-io: each message keeps its real time (NTP), sent to the web page.
#include <cstdarg>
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
    std::deque<LogEntry> logDeque;
    const size_t MAX_LOG_ENTRIES = 50;
    constexpr size_t MAX_LOG_LINE = 256;   // longer messages are cut
    // Before the first NTP answer the clock starts in 1970: a time before this one
    // (2024-01-01) means "not set yet".
    constexpr time_t CLOCK_SET_AFTER = 1704067200;

    // Radio, Wi-Fi, MQTT and the web page can write at the same time: without a lock,
    // the message queue can be corrupted (crash). Created at boot, before the tasks.
    SemaphoreHandle_t logMutex = xSemaphoreCreateMutex();

#if defined(WEBSERVER)
    // Keeps the live log of the web page from flooding during a burst of radio traffic
    // (14 messages in 0.3 s once broke the connection): warnings and errors always go,
    // other messages at most one every 50 ms. They all stay in the stored log.
    // haven-io (audit, architecture): decided by the level (before: by words in the text).
    bool shouldBroadcastLog(LogLevel level) {
        if (level >= LogLevel::Warning) return true;
        static unsigned long lastBroadcastMs = 0;
        const unsigned long now = millis();
        if (now - lastBroadcastMs < 50) return false;
        lastBroadcastMs = now;
        return true;
    }
#endif

#if defined(SYSLOG)
    int syslogSeverity(LogLevel level) {
        switch (level) {
            case LogLevel::Error: return 3;
            case LogLevel::Warning: return 4;
            default: return 6;
        }
    }
#endif

    void logV(LogLevel level, const char *format, va_list args) {
        char buf[MAX_LOG_LINE];
        vsnprintf(buf, sizeof(buf), format, args);
        // One write for the text and its line end: two tasks can no longer mix their lines.
        Serial.printf("%s\r\n", buf);
        if (level != LogLevel::Debug) addLogMessage(level, String(buf));
    }
}

const char *logLevelName(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "debug";
        case LogLevel::Warning: return "warning";
        case LogLevel::Error: return "error";
        default: return "info";
    }
}

#define HAVEN_LOG_FUNCTION(name, level)          \
    void name(const char *format, ...) {         \
        va_list args;                            \
        va_start(args, format);                  \
        logV(level, format, args);               \
        va_end(args);                            \
    }
HAVEN_LOG_FUNCTION(logDebug, LogLevel::Debug)
HAVEN_LOG_FUNCTION(logInfo, LogLevel::Info)
HAVEN_LOG_FUNCTION(logWarning, LogLevel::Warning)
HAVEN_LOG_FUNCTION(logError, LogLevel::Error)
#undef HAVEN_LOG_FUNCTION

time_t logClockNow() {
    const time_t now = time(nullptr);
    return now >= CLOCK_SET_AFTER ? now : 0;
}

void addLogMessage(LogLevel level, const String &msg) {
    if (msg.length() == 0) return;
    const time_t when = logClockNow();
    if (!logMutex || xSemaphoreTake(logMutex, portMAX_DELAY) != pdTRUE) {
        return;
    }
    if (logDeque.size() >= MAX_LOG_ENTRIES) {
        logDeque.pop_front();
    }
    logDeque.push_back({level, msg, when});
#if defined(WEBSERVER)
    const bool broadcast = shouldBroadcastLog(level);
#endif
    xSemaphoreGive(logMutex);

    // Outgoing sends stay outside the lock: they may log themselves.
#if defined(WEBSERVER)
    if (broadcast) {
        broadcastLog(level, msg, when);
    }
#endif
#if defined(SYSLOG)
    sendSyslog(msg, syslogSeverity(level));
#endif
}

std::vector<LogEntry> getLogMessages() {
    if (!logMutex || xSemaphoreTake(logMutex, portMAX_DELAY) != pdTRUE) {
        return {};
    }
    std::vector<LogEntry> logs(logDeque.begin(), logDeque.end());
    xSemaphoreGive(logMutex);
    return logs;
}
