// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : noms du fork réunis ici (DEVICE_HOSTNAME, SETUP_AP_SSID, GATEWAY_NAME, MDNS_URL, MQTT_BASE_TOPIC, MQTT_ID_PREFIX).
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

   Modifié par sqidram (2026) pour Haven-io : renommage, retrait des services du projet d'origine et corrections de stabilité.
 */

#ifndef IOHC_USER_H
#define IOHC_USER_H

#include "board_config.h"
#include <string>

// ---- Identité du fork (haven-io) : à changer ici seulement ----
#define DEVICE_HOSTNAME   "haven-io"            // nom sur le réseau et adresse mDNS (<nom>.local)
#define SETUP_AP_SSID     "haven-io-setup"      // réseau Wi-Fi de configuration
#define GATEWAY_NAME      "Haven-io Gateway"    // nom de la passerelle dans Home Assistant
#define MDNS_URL          "http://" DEVICE_HOSTNAME ".local"
#define MQTT_BASE_TOPIC   "havenio"               // topics MQTT : havenio/<id>/set, havenio/status…
#define MQTT_ID_PREFIX    "havenio_"              // début des identifiants uniques dans Home Assistant
#define OLED_TITLE        "Haven-io"            // texte à côté du logo sur l'écran OLED

// WiFi credentials are set through the setup portal (network SETUP_AP_SSID, page /setup.html)
#define WIFI_SSID ""
#define WIFI_PASSWD ""
inline const char *wifi_ssid = "";
inline const char *wifi_passwd = "";

#define REQUIRE_MINIMUM_WPA2_PSK        // Comment out to enable WEP/WPA1

#define MQTT

// Default MQTT configuration. These values can be changed at runtime through
// the interactive command interface. Leave empty to rely on stored values.
inline std::string mqtt_client_id = DEVICE_HOSTNAME;
inline std::string mqtt_server = "";
inline std::string mqtt_user = "mosquitto";
inline std::string mqtt_password = "";
inline std::string mqtt_discovery_topic = "homeassistant";
inline uint16_t mqtt_port = 1883;

inline std::string github_release_owner = "sisram-fr";
inline std::string github_release_repo = "haven-io";

#define SYSLOG                       // Comment out to disable remote syslog
// Fuseau horaire de la carte (format POSIX). Par défaut : heure de Paris, avec heure d'été.
#define TIME_ZONE "CET-1CEST,M3.5.0,M10.5.0/3"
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
#define HTTP_USERNAME       "admin"
#define HTTP_PASSWORD       "admin"
#if defined(ESP8266)
        #define SERIALSPEED         460800
#elif defined(ESP32)
        #define SERIALSPEED         115200 //921600
#endif

#endif
