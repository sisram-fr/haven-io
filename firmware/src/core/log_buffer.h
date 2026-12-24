// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
#ifndef LOG_BUFFER_H
#define LOG_BUFFER_H
#include <Arduino.h>
#include <vector>

void addLogMessage(const String &msg);
std::vector<String> getLogMessages();

#endif // LOG_BUFFER_H
