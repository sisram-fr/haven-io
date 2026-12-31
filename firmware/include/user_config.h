// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): fork names gathered here (DEVICE_HOSTNAME, SETUP_AP_SSID, GATEWAY_NAME, MDNS_URL, MQTT_BASE_TOPIC, MQTT_ID_PREFIX).
// Modified by sqidram (2026) for Haven-io (audit): unused admin/admin credentials replaced by WEB_USERNAME (optional web password).
// Modified by sqidram (2026) for Haven-io: default time server (DEFAULT_SNTP_SERVER), low battery level (LOW_BATTERY_PERCENT).
// Modified by sqidram (2026) for Haven-io (audit): MQTT settings only accessed through network/mqtt.cpp.
// Modified by sqidram (2026) for Haven-io: default Home Assistant type of a blind (DEFAULT_COVER_CLASS), radio send time limit (TX_AIRTIME_LIMIT_PERCENT).
// Modified by sqidram (2026) for Haven-io (audit): MDNS_URL removed (the address follows the saved name).
// Modified by sqidram (2026) for Haven-io (audit, quality): unused Wi-Fi macros and ESP8266 branch removed, fallback network defaults.
// Modified by sqidram (2026) for Haven-io (security note F5g): accepted range of the fallback network settings.
/*
   Copyright (c) 2024. CRIDP https://github.com/cridp

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

           http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.

   Modified by sqidram (2026) for Haven-io: renaming, removal of the original project's services and stability fixes.
 */

#ifndef IOHC_USER_H
#define IOHC_USER_H

#include "board_config.h"
#include <cstdint>
#include <string>

// ---- Fork identity (haven-io): change it here only ----
#define DEVICE_HOSTNAME   "haven-io"            // default network name and mDNS address (<name>.local), changeable in Settings > Network
#define SETUP_AP_SSID     "haven-io-setup"      // setup Wi-Fi network
#define GATEWAY_NAME      "Haven-io Gateway"    // gateway name in Home Assistant
#define MQTT_BASE_TOPIC   "havenio"               // MQTT topics: havenio/<id>/set, havenio/status...
#define MQTT_ID_PREFIX    "havenio_"              // start of the unique IDs in Home Assistant
#define OLED_TITLE        "Haven-io"            // text next to the logo on the OLED screen
#define DEFAULT_COVER_CLASS "shutter"           // Home Assistant type of a blind until set in its settings
// haven-io: share of each hour the radio may send before scans are refused (868 MHz duty cycle).
// Commands to the blinds are never blocked.
#define TX_AIRTIME_LIMIT_PERCENT 1

// WiFi credentials are set through the setup portal (network SETUP_AP_SSID, page /setup.html)

#define REQUIRE_MINIMUM_WPA2_PSK        // Comment out to enable WEP/WPA1

// Fallback setup network (Settings > Network > Fallback network): default values.
constexpr uint16_t FALLBACK_BOOT_RETRIES = 3;     // failed connections at start-up before it opens
constexpr uint16_t FALLBACK_RUN_RETRIES = 3;      // failed reconnections while running before it opens
constexpr uint16_t FALLBACK_TIMEOUT_S = 600;      // how long it stays open (seconds)
// Accepted range (security note F5g: 0 boot retries opened the setup network at every start).
constexpr uint16_t FALLBACK_RETRIES_MIN = 1;
constexpr uint16_t FALLBACK_RETRIES_MAX = 20;
constexpr uint16_t FALLBACK_TIMEOUT_MIN_S = 30;
constexpr uint16_t FALLBACK_TIMEOUT_MAX_S = 3600;

#define MQTT

// Default MQTT configuration, saved in NVS at the first start. Read and changed only
// in network/mqtt.cpp, under its lock: elsewhere use getMqttSettings() / setMqttSettings().
inline std::string mqtt_client_id = DEVICE_HOSTNAME;
inline std::string mqtt_server = "";
inline std::string mqtt_user = "mosquitto";
inline std::string mqtt_password = "";
inline std::string mqtt_discovery_topic = "homeassistant";
inline uint16_t mqtt_port = 1883;

inline std::string github_release_owner = "sisram-fr";
inline std::string github_release_repo = "haven-io";

#define SYSLOG                       // Comment out to disable remote syslog
// Board time zone (POSIX format). Default: Paris time, with daylight saving.
#define TIME_ZONE "CET-1CEST,M3.5.0,M10.5.0/3"
// Time server used when none is set in the network settings.
#define DEFAULT_SNTP_SERVER "pool.ntp.org"
// Battery level (%) below which Home Assistant gets "battery low" (boards with a battery).
#define LOW_BATTERY_PERCENT 20
#define SYSLOG_SECRET ""  // Optional shared token prepended to each message (set it if your server requires one)
inline bool syslog_enabled = false;    // Allow runtime control of syslog forwarding
inline std::string syslog_server = ""; // Syslog server — empty = no forwarding until set in the web interface
inline uint16_t syslog_port = 5144;    // Syslog server port
inline std::string syslog_tag = "";    // Optional tag prepended to hostname for filtering

// Comment out the next line if no display is connected
#define SSD1306_DISPLAY

// Comment out the next line to disable the built-in web server
#define WEBSERVER

#define HTTP_LISTEN_PORT    80
#define WEB_USERNAME        "admin"   // user name asked by the browser when a web password is set
#define SERIALSPEED         115200   // USB console speed (serial monitor)

#endif
