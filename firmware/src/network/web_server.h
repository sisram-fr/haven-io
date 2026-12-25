// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit): optional web password (setWebPassword).
#ifndef WEB_SERVER_HANDLER_H
#define WEB_SERVER_HANDLER_H

#include <Arduino.h>
#include "user_config.h"
#include <string>

// Forward declaration if ESPAsyncWebServer is used
class ESPAsyncWebServer;

#if defined(WEBSERVER)
void setupWebServer();
void loopWebServer(); // If any loop processing is needed for the web server
void broadcastLog(const String &msg);
void broadcastDevicePosition(const String &id, int position);
void broadcastLastAddress(const String &addr);
// haven-io (audit C1): web password (empty = none). False unless 8 to 64 characters.
static constexpr size_t WEB_PASSWORD_MIN_LEN = 8;
static constexpr size_t WEB_PASSWORD_MAX_LEN = 64;
bool setWebPassword(const std::string &password);
#else
inline void setupWebServer() {}
inline void loopWebServer() {}
#endif

#endif // WEB_SERVER_HANDLER_H
