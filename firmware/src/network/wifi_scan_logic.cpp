// haven-io: steps of the background Wi-Fi scan (see wifi_scan_logic.h).
#include "network/wifi_scan_logic.h"

WifiScanStep nextWifiScanStep(WifiScanState &state, bool running, int found, uint32_t nowMs,
                              uint32_t maxAgeMs) {
    if (running) return WifiScanStep::Wait;
    const bool fresh = state.started && nowMs - state.startedAtMs < maxAgeMs;
    if (!fresh) {
        state.retried = false;
        return WifiScanStep::Start;
    }
    if (found == 0 && !state.retried) {
        state.retried = true;
        return WifiScanStep::StartHidden;
    }
    state.started = false;
    return WifiScanStep::Report;
}
