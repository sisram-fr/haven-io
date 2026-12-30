// haven-io: battery level of the boards that measure it (BATTERY_ADC_PIN in board_config.h).
// The charger chip of the LilyGo boards is not wired to the ESP32: "charging" is an estimate
// from the voltage (it rises, or stays near 4.2 V while USB powers the board).
#ifndef BATTERY_H
#define BATTERY_H

#include <stddef.h>
#include <stdint.h>

struct BatteryStatus {
    bool measured = false;   // the board has a battery measurement
    bool present = false;    // a voltage that looks like a LiPo battery
    uint16_t millivolts = 0;
    uint8_t percent = 0;
    bool charging = false;   // estimate, see above
};

// Charge level of a LiPo cell at rest, from its voltage (piecewise linear curve).
// Used by battery.cpp only on boards with BATTERY_ADC_PIN, which cppcheck does not define.
// cppcheck-suppress unusedFunction
inline uint8_t batteryPercent(uint16_t millivolts) {
    static const uint16_t curve[][2] = {
        {4200, 100}, {4100, 90}, {4000, 79}, {3900, 65}, {3800, 50}, {3750, 40},
        {3700, 30},  {3650, 20}, {3600, 12}, {3500, 5},  {3300, 0},
    };
    const size_t count = sizeof(curve) / sizeof(curve[0]);
    if (millivolts >= curve[0][0]) return 100;
    for (size_t i = 1; i < count; ++i) {
        if (millivolts >= curve[i][0]) {
            const uint16_t hiMv = curve[i - 1][0], loMv = curve[i][0];
            const uint16_t hiPct = curve[i - 1][1], loPct = curve[i][1];
            return static_cast<uint8_t>(loPct + (millivolts - loMv) * (hiPct - loPct) / (hiMv - loMv));
        }
    }
    return 0;
}

// Latest measurement (taken again every 10 seconds at most). Safe to call from any task.
// The board runs on its battery: a battery is measured and it is not charging (no USB).
inline bool runsOnBattery(const BatteryStatus &status) {
    return status.measured && status.present && !status.charging;
}

// Low battery, on battery only (a battery that charges is not "low").
inline bool batteryLow(const BatteryStatus &status, uint8_t thresholdPercent) {
    return runsOnBattery(status) && status.percent < thresholdPercent;
}

BatteryStatus getBatteryStatus();

#endif // BATTERY_H
