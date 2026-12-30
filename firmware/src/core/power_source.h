// haven-io: guesses whether the board is plugged in (USB) or runs on its battery, from the
// battery voltage only: the charger chip of the LilyGo boards is not wired to the ESP32.
// Without any hardware: tested on the PC (pio test -e native). Used by core/battery.cpp.
//
// - Plugged in until shown otherwise: a wrong "on battery" turns the screen off and lowers the
//   Wi-Fi power on USB, a late one only saves a little less.
// - The last clear move of the voltage decides: up = plugged in (charging), down = on battery
//   (unplugging makes it drop within a minute or two; a slow discharge shows within ~20 min).
// - A flat voltage keeps the previous state (a full battery on USB does not move).
// - Above FULL_REST_MV a drop proves nothing: a battery charged full on USB settles from 4.2 V
//   to about 4.1 V once the charger stops. Unplugged near full, saving starts below 4.05 V.
// - A low voltage that does not rise for a while is a battery that discharges.
#ifndef POWER_SOURCE_H
#define POWER_SOURCE_H

#include <stddef.h>
#include <stdint.h>

class PowerSourceEstimator {
public:
    static constexpr uint16_t ON_USB_MV = 4150;      // only reached while USB charges the battery
    static constexpr uint16_t MOVE_MV = 20;          // smaller moves are noise or load changes
    static constexpr uint16_t FULL_REST_MV = 4050;   // a full battery on USB stays above (recharge)
    static constexpr uint16_t LOW_MV = 3700;         // a battery this low on USB would be charging
    static constexpr size_t SAMPLES_PER_POINT = 6;   // one point = the average of 6 samples (1 min)
    static constexpr size_t HISTORY = 30;            // points kept: the last 30 minutes
    static constexpr size_t LOW_MIN_POINTS = 10;     // low and not rising for 10 minutes

    // One measurement (every 10 s); returns true while the board seems plugged in.
    bool add(uint16_t millivolts);

private:
    bool decide(uint16_t millivolts) const;

    bool external_ = true;
    uint32_t sum_ = 0;
    size_t sumCount_ = 0;
    uint16_t points_[HISTORY] = {};  // oldest first
    size_t pointCount_ = 0;
};

#endif // POWER_SOURCE_H
