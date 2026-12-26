// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit, architecture): one log API with a level.
// Modified by sqidram (2026) for Haven-io: real time (NTP) of each message.
#ifndef LOG_BUFFER_H
#define LOG_BUFFER_H
#include <Arduino.h>
#include <vector>
#include <ctime>

// haven-io (audit, architecture): every message of the firmware goes through these functions
// (before: Serial.printf, printf, ESP_LOGx and addLogMessage mixed, without a level).
//  - Debug: serial port only.
//  - Info, Warning, Error: serial port, log kept for the web page (with its level), syslog.
// Not for the answers of console commands (help, list1W, cat...): those stay on Serial.
// Not in the radio timing code (send ticker): it uses ets_printf, which takes no lock.
enum class LogLevel : uint8_t { Debug, Info, Warning, Error };

void logDebug(const char *format, ...) __attribute__((format(printf, 1, 2)));
void logInfo(const char *format, ...) __attribute__((format(printf, 1, 2)));
void logWarning(const char *format, ...) __attribute__((format(printf, 1, 2)));
void logError(const char *format, ...) __attribute__((format(printf, 1, 2)));

// A message already formatted (e.g. a decoded radio frame), without printing it on Serial.
void addLogMessage(LogLevel level, const String &msg);

// "debug", "info", "warning" or "error" (sent to the web page).
const char *logLevelName(LogLevel level);

struct LogEntry {
    LogLevel level;
    String text;
    time_t time;  // haven-io: when it was written (NTP clock), 0 = clock not set yet
};

// haven-io: the real time once the clock is set by NTP, else 0.
time_t logClockNow();
std::vector<LogEntry> getLogMessages();

#endif // LOG_BUFFER_H
