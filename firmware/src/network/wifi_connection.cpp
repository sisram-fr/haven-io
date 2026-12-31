// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (portal): home-made Wi-Fi portal instead of WiFiManager.
// Modified by sqidram (2026) for Haven-io (cleanup): fork names taken from user_config.h, old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: default time server from user_config.h (DEFAULT_SNTP_SERVER).
// Modified by sqidram (2026) for Haven-io (audit): minimum WPA2 as named (B3); mDNS uses the saved name, deviceHostname() (B5).
// Modified by sqidram (2026) for Haven-io (audit, quality): fallback defaults from user_config.h, unused PORTAL_TIMEOUT removed, comments translated.
// Modified by sqidram (2026) for Haven-io (audit, architecture): messages through the log API (no more double serial + web lines).
// Modified by sqidram (2026) for Haven-io (security note F5g): fallback settings read within their range.
// Modified by sqidram (2026) for Haven-io: MQTT state read through mqttConnected().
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

#include "network/wifi_connection.h"
#include "network/fallback_settings.h"
#include "display/oled.h"
#include "user_config.h"
#include "core/nvs.h"
#include "core/log_buffer.h"
#if defined(MQTT)
#include "network/mqtt.h"
#endif
#if defined(SYSLOG)
#include "network/syslog_client.h"
#endif
#include <DNSServer.h>
#include <esp_wifi.h>   // was included by WiFiManager
#include <ESPmDNS.h>
#include "radio/ticker_us.h"
#include <tuple>
#include <algorithm>

const uint32_t WIFI_NOTIFY_GOT_IP = BIT0;
const uint32_t WIFI_NOTIFY_DISCONNECTED = BIT1;
const uint32_t WIFI_NOTIFY_RECONNECT = BIT2;
static constexpr uint32_t WIFI_STACK_RESET_AFTER_MS = 120000;  // 2 min disconnected -> reset the WiFi stack
static constexpr uint32_t WIFI_RESTART_AFTER_MS = 1800000;     // 30 min disconnected -> restart the device

// below variables are thread safe because of the use of a single task that reads/modifies them (except for wifiStatus, but that one has atomic fields)
TimersUS::TickerUsESP32 wifiReconnectTimer {};
TimersUS::TickerUsESP32 rssiTimer {};
static uint32_t s_wifiDisconnectedSinceMs = 0;
static uint32_t s_lastWiFiStackResetMs = 0;
static uint16_t s_wifiReconnectAttempts = 0;
WiFiStatus wifiStatus = { ConnState::Disconnected, 0, 0 };

TaskHandle_t wifiWorkerTaskHandle = NULL;
bool mdnsStarted = false;
bool webServerStarted = false;

// haven-io: home-made Wi-Fi setup portal, served by the main web server.
// It replaces WiFiManager (~100 KB less firmware) and uses the same API as the interface.
static const IPAddress SETUP_AP_IP(192, 168, 4, 1);
static constexpr uint8_t SETUP_AP_CHANNEL = 6;
static constexpr uint32_t SETUP_STA_RETRY_MS = 30000;  // retry the saved Wi-Fi every 30 s
static DNSServer s_setupDns;
static std::atomic<bool> s_setupPortalActive{false};

bool isSetupPortalActive() {
    return s_setupPortalActive.load();
}

IPAddress setupPortalIP() {
    return SETUP_AP_IP;
}

// Same formula as WiFiManager::getRSSIasQuality().
static int rssiToQuality(int rssi) {
    if (rssi <= -100) return 0;
    if (rssi >= -50)  return 100;
    return 2 * (rssi + 100);
}

static void notifyWiFiWorker(uint32_t bits) {
    if (wifiWorkerTaskHandle != NULL) {
        xTaskNotify(wifiWorkerTaskHandle, bits, eSetBits);
    }
}

static void rssiTimerCb() {
    if (WiFi.status() == WL_CONNECTED) {
        wifiStatus.rssi = WiFi.RSSI();
        wifiStatus.signalStrengthPercent = rssiToQuality(wifiStatus.rssi);
    }
}

static void wifiReconnectTimerCb() {
    notifyWiFiWorker(WIFI_NOTIFY_RECONNECT);
}

static void ensureWebServerStarted() {
    if (!webServerStarted) {
        setupWebServer();
        webServerStarted = true;
    }
}

static void onMqttAfterWifi() {
#if defined(MQTT)
        // Establish MQTT connection if needed and MQTT client is initialized
        if (!mqttConnected() && mqttStatus != ConnState::Connecting) {
            connectToMqtt();
        }
#endif
}

// haven-io: synchronise the clock as soon as Wi-Fi is connected.
// Before, the SNTP server from the network settings was saved but never used:
// the clock stayed in 1970 (wrongly dated logs and syslog).
static void startTimeSync() {
    static char sntpServer[128] = DEFAULT_SNTP_SERVER;   // must stay valid: SNTP keeps this pointer
    std::string saved;
    if (nvs_read_string(NVS_KEY_NET_SNTP, saved) && !saved.empty()) {
        strncpy(sntpServer, saved.c_str(), sizeof(sntpServer) - 1);
        sntpServer[sizeof(sntpServer) - 1] = '\0';
    }
    configTzTime(TIME_ZONE, sntpServer);
    logInfo("Time sync started with %s", sntpServer);
}

static void handleWifiConnected() {
    if (WiFi.status() == WL_CONNECTED) {
        wifiStatus.connectionStatus = ConnState::Connected;
        wifiStatus.rssi = WiFi.RSSI();
        wifiStatus.signalStrengthPercent = rssiToQuality(wifiStatus.rssi);
        s_wifiDisconnectedSinceMs = 0;
        s_lastWiFiStackResetMs = 0;
        s_wifiReconnectAttempts = 0;

        if (WiFi.getMode() == WIFI_AP_STA) {
            logInfo("WiFi: connected, disabling fallback AP mode");
            WiFi.mode(WIFI_STA);
        }

        wifiReconnectTimer.detach();
        rssiTimer.attach(5, rssiTimerCb);
        updateDisplayStatus();

        if (!mdnsStarted) {
            // haven-io (audit B5): the saved name (before: always DEVICE_HOSTNAME).
            if (!MDNS.begin(deviceHostname().c_str())) {
                logWarning("WiFi: mDNS start failed");
            } else {
                mdnsStarted = true;
                logInfo("WiFi: mDNS started at http://%s.local", deviceHostname().c_str());
            }
        }

        startTimeSync();
        ensureWebServerStarted();
        onMqttAfterWifi();
#if defined(SYSLOG)
        resetSyslog();
        initSyslog();
#endif
    }
}

static void configureWifiDisconnected() {
    logWarning("WiFi: connection lost (event)");
    wifiStatus.connectionStatus = ConnState::Disconnected;
    wifiStatus.signalStrengthPercent = 0;
    wifiStatus.rssi = 0;
    if (s_wifiDisconnectedSinceMs == 0) {
        s_wifiDisconnectedSinceMs = millis();
    }
    rssiTimer.detach();
    wifiReconnectTimer.attach(10, wifiReconnectTimerCb);
    mdnsStarted = false;
    updateDisplayStatus();
}

static void handleWifiDisconnected() {
    if (wifiStatus.connectionStatus == ConnState::Connected) {
        configureWifiDisconnected();
    }
}

static void applyAdvancedWiFiSettings() {
    wifi_config_t config;
    if (esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK) {
        config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;   
#ifdef REQUIRE_MINIMUM_WPA2_PSK  
        // This is necessary to prevent the device from Evil Twin attacks, where an attacker creates an additional network with the same
        // SSID as the one selected. WPA2_PSK will detect that and even prevent sending the password. 

        // Enable minimal WPA2_PSK level (also allows WPA3 or other more secure modes)
        // haven-io (audit B3): WPA2 as the name says (before: WIFI_AUTH_WPA_PSK, i.e. WPA1 accepted).
        config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
#endif // REQUIRE_MINIMUM_WPA2_PSK
        esp_wifi_set_config(WIFI_IF_STA, &config);
    }
}

static std::string getConfiguredSSID() {
    wifi_config_t conf {};
    if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) {
        return {};
    }

    return std::string(reinterpret_cast<const char*>(conf.sta.ssid));
}

String getConfiguredWiFiSSID() {
    return String(getConfiguredSSID().c_str());
}

void saveWiFiCredentials(const String &ssid, const String &password) {
    wifi_config_t conf {};
    esp_wifi_get_config(WIFI_IF_STA, &conf);

    // Empty password = keep the old one, but only for the same network
    // (otherwise it is an open network).
    String passwordToSave = password;
    if (passwordToSave.length() == 0 && ssid == String(reinterpret_cast<const char*>(conf.sta.ssid))) {
        passwordToSave = String(reinterpret_cast<const char*>(conf.sta.password));
    }

    WiFi.persistent(true);
    if (isSetupPortalActive()) {
        // haven-io: in setup mode, save without connecting right away,
        // so as not to cut the "setup" network before the page got the answer.
        // The board then restarts and connects to the new network.
        memset(conf.sta.ssid, 0, sizeof(conf.sta.ssid));
        memset(conf.sta.password, 0, sizeof(conf.sta.password));
        memcpy(conf.sta.ssid, ssid.c_str(), std::min<size_t>(ssid.length(), sizeof(conf.sta.ssid)));
        memcpy(conf.sta.password, passwordToSave.c_str(), std::min<size_t>(passwordToSave.length(), sizeof(conf.sta.password) - 1));
        esp_wifi_set_storage(WIFI_STORAGE_FLASH);
        esp_wifi_set_config(WIFI_IF_STA, &conf);
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid.c_str(), passwordToSave.c_str());
}

static bool readNetworkStringValue(const char *key, String &out) {
    std::string value;
    if (!nvs_read_string(key, value) || value.empty()) {
        return false;
    }
    out = String(value.c_str());
    return true;
}

static String readNetworkString(const char *key, const char *defaultValue = "") {
    String value;
    return readNetworkStringValue(key, value) ? value : String(defaultValue);
}

static bool parseIPAddressValue(const String &value, IPAddress &address) {
    return value.length() > 0 && address.fromString(value);
}

const String &deviceHostname() {
    static const String hostname = [] {
        String saved = readNetworkString(NVS_KEY_NET_HOST, DEVICE_HOSTNAME);
        saved.trim();
        return saved.length() > 0 ? saved : String(DEVICE_HOSTNAME);
    }();
    return hostname;
}

static void applySavedNetworkSettings() {
    const String &hostname = deviceHostname();
    WiFi.setHostname(hostname.c_str());

    bool dhcp = true;
    nvs_read_bool(NVS_KEY_NET_DHCP, dhcp);
    if (dhcp) {
        return;
    }

    IPAddress ip, gateway, mask, dns1, dns2;
    const bool hasIp = parseIPAddressValue(readNetworkString(NVS_KEY_NET_IP), ip);
    const bool hasGateway = parseIPAddressValue(readNetworkString(NVS_KEY_NET_GW), gateway);
    const bool hasMask = parseIPAddressValue(readNetworkString(NVS_KEY_NET_MASK), mask);
    parseIPAddressValue(readNetworkString(NVS_KEY_NET_DNS1), dns1);
    parseIPAddressValue(readNetworkString(NVS_KEY_NET_DNS2), dns2);

    if (hasIp && hasGateway && hasMask) {
        if (!WiFi.config(ip, gateway, mask, dns1, dns2)) {
            logWarning("WiFi: static network config failed, falling back to DHCP");
        }
    } else {
        logWarning("WiFi: static network config incomplete, falling back to DHCP");
    }
}

static bool readFallbackEnabled() {
    bool enabled = true;
    nvs_read_bool(NVS_KEY_FB_ENABLED, enabled);
    return enabled;
}

static uint16_t readFallbackU16(const char *key, uint16_t fallback) {
    uint16_t value = fallback;
    nvs_read_u16(key, value);
    return value;
}

static uint32_t readFallbackTimeoutMs() {
    const uint16_t timeoutSeconds = clampFallbackTimeout(readFallbackU16(NVS_KEY_FB_TIMEOUT, FALLBACK_TIMEOUT_S));
    return static_cast<uint32_t>(timeoutSeconds) * 1000UL;
}

static void resetWiFiStack() {
    logWarning("WiFi: resetting the WiFi stack after a long disconnection");
    WiFi.disconnect(false, false);
    vTaskDelay(pdMS_TO_TICKS(250));
    WiFi.mode(WIFI_OFF);
    vTaskDelay(pdMS_TO_TICKS(500));
    WiFi.mode(WIFI_STA);
    applySavedNetworkSettings();
    applyAdvancedWiFiSettings();
    WiFi.begin();
    s_lastWiFiStackResetMs = millis();
}

static void runConfigPortal(const std::string& ssid, bool hasWifiConfiguration);

static void triggerWiFiReconnect() {
    if (WiFi.status() != WL_CONNECTED) {
        logInfo("WiFi: Trigger WiFi reconnect...");
        applyAdvancedWiFiSettings();
        WiFi.mode(WIFI_STA);
        WiFi.begin();
        s_wifiReconnectAttempts++;

        const uint32_t now = millis();

        // After N failed reconnect attempts, open a fallback AP so the
        // device stays reachable for reconfiguration.
        const uint16_t runtimeFallbackRetries = clampFallbackRetries(readFallbackU16(NVS_KEY_FB_RUN, FALLBACK_RUN_RETRIES));
        if (readFallbackEnabled() && runtimeFallbackRetries > 0 &&
            s_wifiReconnectAttempts >= runtimeFallbackRetries) {
            logWarning("WiFi: opening fallback AP after reconnect retries");
            s_wifiReconnectAttempts = 0;
            runConfigPortal(getConfiguredSSID(), true);
            return;
        }

        if (s_wifiDisconnectedSinceMs != 0) {
            if (static_cast<int32_t>(now - s_wifiDisconnectedSinceMs) >= static_cast<int32_t>(WIFI_STACK_RESET_AFTER_MS) &&
                static_cast<int32_t>(now - s_lastWiFiStackResetMs) >= static_cast<int32_t>(WIFI_STACK_RESET_AFTER_MS)) {
                resetWiFiStack();
            }

            if (static_cast<int32_t>(now - s_wifiDisconnectedSinceMs) >= static_cast<int32_t>(WIFI_RESTART_AFTER_MS)) {
                logWarning("WiFi: disconnected too long, restarting device");
                esp_restart();
            }
        }
    }
}

static std::tuple<int, int> millisToMinutesAndSeconds(long millis) {
    auto secondsRemaining = millis / 1000;
    return { secondsRemaining / 60, secondsRemaining % 60 };
}

static void startSetupAccessPoint() {
    WiFi.mode(WIFI_AP_STA);  // keep the "client" Wi-Fi to be able to join the saved network
    WiFi.softAPConfig(SETUP_AP_IP, SETUP_AP_IP, IPAddress(255, 255, 255, 0));
    // Open network, as before with WiFiManager. In setup mode, the API is limited
    // to Wi-Fi and network (see web_server.cpp, setupPortalGuard).
    WiFi.softAP(SETUP_AP_SSID, nullptr, SETUP_AP_CHANNEL);
    // Every address leads to the board: the phone opens the page by itself (captive portal).
    s_setupDns.setErrorReplyCode(DNSReplyCode::NoError);
    s_setupDns.start(53, "*", SETUP_AP_IP);
    s_setupPortalActive = true;
    ensureWebServerStarted();
    logInfo("WiFi: setup AP '%s' open, page http://%s/setup.html", SETUP_AP_SSID, SETUP_AP_IP.toString().c_str());
}

static void stopSetupAccessPoint() {
    s_setupPortalActive = false;
    s_setupDns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
}

static void runConfigPortal(const std::string& ssid, bool hasWifiConfiguration) {
    if (hasWifiConfiguration) {
        logWarning("WiFi: configured network not found, opening setup AP " SETUP_AP_SSID);
    } else {
        logInfo("WiFi: no network configured, opening setup AP " SETUP_AP_SSID);
    }

    applyAdvancedWiFiSettings();
    // haven-io: on the very first boot (no saved Wi-Fi), the setup network
    // stays open with no time limit; before, it could close before you were done.
    // Fixed channel (6): network easier to find. (Ideas from djbenbe, commit 18ad229.)
    const uint32_t portalTimeoutMs = hasWifiConfiguration ? readFallbackTimeoutMs() : 0;
    startSetupAccessPoint();

    const unsigned long portalStartTime = millis();
    unsigned long lastStaRetry = millis();
    unsigned long lastDisplay = 0;
    bool portalClosed = false;
    while (!portalClosed) {
        s_setupDns.processNextRequest();

        const long millisRemaining = portalTimeoutMs == 0 ? 0 : static_cast<long>(portalTimeoutMs) - static_cast<long>(millis() - portalStartTime);
        if (millis() - lastDisplay >= 1000) {
            lastDisplay = millis();
            // Keep telling this info to keep it visible on the display
            if (hasWifiConfiguration) {
                displayCustomMessage("WiFi not found.", ssid.c_str());
            } else {
                displayCustomMessage("WiFi not configured.");
            }
            displayCustomMessage("Setup WiFi AP", SETUP_AP_SSID);
            if (portalTimeoutMs > 0) {
                auto remainingTime = millisToMinutesAndSeconds(millisRemaining);
                displayCustomMessage("Remaining time", format("%2dm %02ds", std::get<0>(remainingTime), std::get<1>(remainingTime)).c_str());
            } else {
                displayCustomMessage("Remaining time", "disabled");
            }
        }

        // The saved network may be back: retry from time to time,
        // but not when someone is connected to the "setup" network (scanning changes the channel).
        if (hasWifiConfiguration && WiFi.status() != WL_CONNECTED &&
            WiFi.softAPgetStationNum() == 0 && millis() - lastStaRetry >= SETUP_STA_RETRY_MS) {
            lastStaRetry = millis();
            WiFi.begin();
        }

        vTaskDelay(pdMS_TO_TICKS(20));

        if (WiFi.status() == WL_CONNECTED) {
            logInfo("WiFi: connected, closing setup portal");
            portalClosed = true;
        } else if (portalTimeoutMs > 0 && millisRemaining < 0) {
            logInfo("WiFi: Setup portal timeout, closing portal...");
            portalClosed = true;

            if (hasWifiConfiguration) {
                logInfo("WiFi: Device keeps waiting for connection on network: %s. Restart to re-open the setup portal.", ssid.c_str());
            } else {
                logInfo("WiFi: Restart the device manually to re-open the setup portal!");
            }
        }
    }

    stopSetupAccessPoint();
    if (hasWifiConfiguration && WiFi.status() != WL_CONNECTED) {
        WiFi.begin();
    }
    clearDisplayMessages();
}

static void wifiWorker(void * pvParameters) {
    wl_status_t status = WL_DISCONNECTED;

    WiFi.mode(WIFI_STA);

    const std::string ssid = getConfiguredSSID();
    const bool hasWifiConfiguration = !ssid.empty();
    if (hasWifiConfiguration) {
        const uint16_t bootRetries = clampFallbackRetries(readFallbackU16(NVS_KEY_FB_BOOT, FALLBACK_BOOT_RETRIES));
        for (uint16_t attempt = 0; attempt < bootRetries && status != WL_CONNECTED; ++attempt) {
            applyAdvancedWiFiSettings();
            WiFi.begin();
            logInfo("WiFi: Attempt connection to '%s' (%u/%u)...", ssid.c_str(), attempt + 1, bootRetries);
            status = (wl_status_t)WiFi.waitForConnectResult(10000);
        }
    }
    if (status != WL_CONNECTED) {
        // If there's no saved network, we always need the portal so the
        // device can be configured at all. If a network IS configured but
        // unreachable, only open the portal when fallback AP is enabled.
        if (!hasWifiConfiguration || readFallbackEnabled()) {
            runConfigPortal(ssid, hasWifiConfiguration);
        }
    }

    if (WiFi.status() != WL_CONNECTED) {
        configureWifiDisconnected();
    }

    uint32_t events = 0;
    while (true) {
        xTaskNotifyWait(0, UINT32_MAX, &events, portMAX_DELAY);

        if ((events & WIFI_NOTIFY_DISCONNECTED) != 0) {
            handleWifiDisconnected();
        }

        if ((events & WIFI_NOTIFY_RECONNECT) != 0) {
            triggerWiFiReconnect();
        }

        if ((events & WIFI_NOTIFY_GOT_IP) != 0 &&
            wifiStatus.connectionStatus != ConnState::Connected) {
            handleWifiConnected();
        }
    }
}

static void onWiFiEvent(WiFiEvent_t event) {
    switch (event) {
        case ARDUINO_EVENT_WIFI_STA_GOT_IP:
            notifyWiFiWorker(WIFI_NOTIFY_GOT_IP);
            break;

        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
            notifyWiFiWorker(WIFI_NOTIFY_DISCONNECTED);
            break;
            
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void initWifi() {
    // Set hostname (and any saved static IP config) before the WiFi stack
    // initialises so the DHCP client advertises the correct name from the
    // very first connection attempt, including after auto-reconnects where
    // the connect task never runs.
    applySavedNetworkSettings();

    xTaskCreatePinnedToCore(wifiWorker, "WiFi_Worker", 8192, NULL, 3, &wifiWorkerTaskHandle, 1);

    WiFi.onEvent(onWiFiEvent);
    WiFi.setAutoReconnect(true);

    logInfo("WiFi MAC: %s", WiFi.macAddress().c_str());
}

void clearWifi() {
    WiFi.eraseAP();
    esp_restart();
}
