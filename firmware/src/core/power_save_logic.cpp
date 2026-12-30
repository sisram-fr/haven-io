// haven-io: decisions of the power saving on battery (see power_save_logic.h).
#include "core/power_save_logic.h"

PowerSaveDecision PowerSaveLogic::update(bool enabled, const BatteryStatus &battery, bool homeWifi,
                                         uint32_t nowMs, uint8_t lowPercent) {
    PowerSaveDecision d;

    const bool low = batteryLow(battery, lowPercent);
    d.batteryBecameLow = low && !low_;
    low_ = low;

    const bool save = enabled && runsOnBattery(battery);
    if (save != active_) {
        active_ = save;
        activeSinceMs_ = nowMs;
        d.activeChanged = true;
    }
    d.active = active_;

    // Only on the home network: the setup network (access point) is left alone.
    if (homeWifi) {
        const WifiState wanted = save ? WifiState::On : WifiState::Off;
        if (wanted != wifi_) {
            wifi_ = wanted;
            d.applyWifi = true;
            d.wifiSaving = save;
        }
    } else {
        wifi_ = WifiState::Unknown;
    }

    d.screenAsleep = save && nowMs - activeSinceMs_ >= SCREEN_DELAY_MS;
    return d;
}
