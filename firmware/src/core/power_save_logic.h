// haven-io: decisions of the power saving on battery (core/power_saver), without any hardware:
// tested on the PC (pio test -e native). power_saver.cpp applies them (Wi-Fi, screen, log).
#ifndef POWER_SAVE_LOGIC_H
#define POWER_SAVE_LOGIC_H

#include "core/battery.h"
#include <stdint.h>

struct PowerSaveDecision {
    bool activeChanged = false;     // saving just started or stopped (written to the log)
    bool active = false;            // the board saves power now
    bool applyWifi = false;         // apply the Wi-Fi settings below now
    bool wifiSaving = false;        // deeper Wi-Fi sleep and lower transmit power
    bool screenAsleep = false;      // screen off (after a delay on battery)
    bool batteryBecameLow = false;  // warn once in the log
};

class PowerSaveLogic {
public:
    static constexpr uint32_t SCREEN_DELAY_MS = 30000;  // screen off after 30 s on battery

    // enabled: the user setting; homeWifi: connected to the home network (station mode).
    PowerSaveDecision update(bool enabled, const BatteryStatus &battery, bool homeWifi,
                             uint32_t nowMs, uint8_t lowPercent);

private:
    // Wi-Fi settings applied: unknown after a disconnection (a restarted Wi-Fi starts
    // again with its defaults), so they are applied again once connected.
    enum class WifiState { Unknown, Off, On };
    bool active_ = false;
    uint32_t activeSinceMs_ = 0;
    WifiState wifi_ = WifiState::Unknown;
    bool low_ = false;
};

#endif // POWER_SAVE_LOGIC_H
