// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: access to the setup portal state.
// Modified by sqidram (2026) for Haven-io (audit): deviceHostname() (B5).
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
*/

#ifndef WIFI_HELPER_H
#define WIFI_HELPER_H

#include "core/console.h"
#include <WiFi.h>
#include <atomic>

extern struct WiFiStatus {
  std::atomic<ConnState> connectionStatus;
  std::atomic<int> signalStrengthPercent;
  std::atomic<int> rssi;
} wifiStatus;


void initWifi();
void clearWifi();
String getConfiguredWiFiSSID();
// haven-io (audit B5): network name of the board, read once at start-up (Settings > Network,
// default DEVICE_HOSTNAME). Used for DHCP, mDNS (<name>.local) and the OLED screen.
const String &deviceHostname();
void saveWiFiCredentials(const String &ssid, const String &password);

// haven-io: setup portal (open SETUP_AP_SSID network when Wi-Fi is missing)
bool isSetupPortalActive();
IPAddress setupPortalIP();

#endif // WIFI_HELPER_H
