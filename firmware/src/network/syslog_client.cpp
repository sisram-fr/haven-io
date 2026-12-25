// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: renaming and removal of the original project's services.
// Modified by sqidram (2026) for Haven-io: never-called timestamp functions removed (the server dates messages on arrival).
// Modified by sqidram (2026) for Haven-io (audit, quality): compiler warnings fixed.
#include "network/syslog_client.h"
#include "user_config.h"   // provides SYSLOG, syslog_server, syslog_port

#if defined(SYSLOG)

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_log.h>
#include <esp_random.h>
#include "core/nvs.h"
#include <time.h>

// ===== Config (adjust if you like) =====
#ifndef SYSLOG_FACILITY
#define SYSLOG_FACILITY 16           // local0
#endif

#ifndef SYSLOG_APP
#define SYSLOG_APP DEVICE_HOSTNAME   // haven-io: program name seen by rsyslog (%PROGRAMNAME%)
#endif


namespace {
    WiFiUDP      syslogUdp;
    IPAddress    syslogIP;
    bool         syslogReady  = false;
    bool         configLoaded = false;
    [[maybe_unused]] static const char *TAG = "SYSLOG";  // unused when debug logs are compiled out

    inline int pri(int facility, int severity) {
        if (severity < 0) severity = 6;     // default info
        if (severity > 7) severity = 7;
        return facility * 8 + severity;
    }

    void ensureConfigLoaded() {
        if (configLoaded) {
            return;
        }

        bool enabled = syslog_enabled;
        if (nvs_read_bool(NVS_KEY_SYSLOG_ENABLED, enabled)) {
            syslog_enabled = enabled;
        } else {
            nvs_write_bool(NVS_KEY_SYSLOG_ENABLED, syslog_enabled);
        }

        if (!nvs_read_string(NVS_KEY_SYSLOG_SERVER, syslog_server)) {
            // No server stored yet — leave empty (no forwarding until the user sets one)
            syslog_server = "";
            nvs_write_string(NVS_KEY_SYSLOG_SERVER, syslog_server);
        }

        if (!nvs_read_u16(NVS_KEY_SYSLOG_PORT, syslog_port)) {
            syslog_port = 5144;
            nvs_write_u16(NVS_KEY_SYSLOG_PORT, syslog_port);
        }

        if (!nvs_read_string(NVS_KEY_SYSLOG_TAG, syslog_tag) || syslog_tag.empty()) {
            // Auto-generate a random 8-char hex ID on first boot
            char generated[9];
            snprintf(generated, sizeof(generated), "%08x", esp_random());
            syslog_tag = generated;
            nvs_write_string(NVS_KEY_SYSLOG_TAG, syslog_tag);
        }

        configLoaded = true;
    }

    String currentHostIdent() {
        const char *h = WiFi.getHostname();
        if (h && *h) return String(h);
        return WiFi.localIP().toString();
    }
}

// Initialize UDP + resolve syslog IP from user_config.h
void initSyslog() {
    ensureConfigLoaded();

    ESP_LOGD(TAG, "Init syslog: enabled=%d server='%s' port=%u",
             syslog_enabled ? 1 : 0, syslog_server.c_str(), syslog_port);

    if (!syslog_enabled) {
        ESP_LOGD(TAG, "Syslog disabled - not initializing");
        resetSyslog();
        return;
    }

    if (syslog_server.empty()) {
        ESP_LOGD(TAG, "Syslog server not set");
        resetSyslog();
        return;
    }

    if (syslog_port == 0) {  // uint16_t: never above 65535
        ESP_LOGD(TAG, "Invalid syslog port: %u", syslog_port);
        resetSyslog();
        return;
    }

    if (!syslogIP.fromString(syslog_server.c_str())) {
        if (WiFi.hostByName(syslog_server.c_str(), syslogIP) != 1) {
            ESP_LOGD(TAG, "Unable to resolve syslog server: %s", syslog_server.c_str());
            resetSyslog();
            return;
        }
    }

    if (!syslogReady) {
        syslogUdp.begin(0);
        syslogReady = true;
    }

    ESP_LOGD(TAG, "Syslog initialized with IP: %s", syslogIP.toString().c_str());
}

// Real sender with RFC header
void sendSyslog(const String &msg, int severity) {
    ensureConfigLoaded();
    if (!syslog_enabled) {
        return;
    }
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }
    if (!syslogReady) {
        ESP_LOGD(TAG, "Syslog not ready, initializing");
        initSyslog();
    }
    if (!syslog_enabled || !syslogReady) {
        ESP_LOGD(TAG, "Syslog initialization failed");
        return;
    }

    const int p     = pri(SYSLOG_FACILITY, severity);
    const String base = currentHostIdent();
    const String ho = syslog_tag.empty() ? base : (syslog_tag.c_str() + String("-") + base);

    // No timestamp — device has no NTP so Jan 1 epoch would be rejected by syslog servers.
    // The receiver timestamps the message on arrival instead.
    const String header = "<" + String(p) + ">" + ho + " " + SYSLOG_APP + ": ";
    const String wire   = header + "[" SYSLOG_SECRET "] " + msg;

    ESP_LOGD(TAG, "Sending syslog (len=%u): %s", wire.length(), wire.c_str());
    syslogUdp.beginPacket(syslogIP, syslog_port);
    syslogUdp.write(reinterpret_cast<const uint8_t*>(wire.c_str()), wire.length());
    [[maybe_unused]] const int result = syslogUdp.endPacket();  // only read by a debug log
    ESP_LOGD(TAG, "Message send result: %d", result);
}

// Legacy overload without severity (defaults to info)
void sendSyslog(const String &msg) {
    sendSyslog(msg, 6);
}

void resetSyslog() {
    if (syslogReady) {
        syslogUdp.stop();
        syslogReady = false;
    }
}

#else  // !SYSLOG

// No-op definitions so you can build without SYSLOG
void initSyslog() {}
void resetSyslog() {}
void sendSyslog(const String &) {}
void sendSyslog(const String &, int) {}


#endif // SYSLOG
