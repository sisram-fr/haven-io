// haven-io: steps of the background Wi-Fi scan of /api/wifi-scan, without any hardware
// (tested on the PC). web_server.cpp starts the scans and sends the answers.
#ifndef WIFI_SCAN_LOGIC_H
#define WIFI_SCAN_LOGIC_H

#include <stdint.h>

enum class WifiScanStep {
    Wait,         // a scan is running: answer "scanning"
    Start,        // start a new scan (visible networks)
    StartHidden,  // nothing found: scan once more, with the hidden networks
    Report,       // send the networks found
};

struct WifiScanState {
    bool started = false;     // a scan was started for the page and not reported yet
    bool retried = false;     // the scan with hidden networks was done
    uint32_t startedAtMs = 0;
};

// running: a scan is in progress; found: networks of the last finished scan (negative: none).
// Results older than maxAgeMs are not reused: a new scan is started.
WifiScanStep nextWifiScanStep(WifiScanState &state, bool running, int found, uint32_t nowMs,
                              uint32_t maxAgeMs);

#endif // WIFI_SCAN_LOGIC_H
