// haven-io: battery level and power source estimate (see battery.h).
#include "core/battery.h"
#include "core/power_source.h"
#include "board_config.h"

#if defined(BATTERY_ADC_PIN)
#include <Arduino.h>
#include <mutex>

namespace {
constexpr uint32_t SAMPLE_PERIOD_MS = 10000;   // one measurement every 10 s
constexpr int SAMPLES_PER_MEASURE = 16;        // averaged: the ADC is noisy
constexpr uint16_t MIN_BATTERY_MV = 3000;      // below: no battery (floating input)

std::mutex s_mutex;
BatteryStatus s_status;
uint32_t s_lastSampleMs = 0;
bool s_sampled = false;
PowerSourceEstimator s_source;  // plugged in or on battery (core/power_source)

uint16_t measureMillivolts() {
    uint32_t sum = 0;
    for (int i = 0; i < SAMPLES_PER_MEASURE; ++i) {
        sum += analogReadMilliVolts(BATTERY_ADC_PIN);
    }
    return static_cast<uint16_t>(sum / SAMPLES_PER_MEASURE * BATTERY_DIVIDER);
}

void sample() {
    const uint16_t mv = measureMillivolts();

    s_status.measured = true;
    s_status.millivolts = mv;
    s_status.present = mv >= MIN_BATTERY_MV;
    s_status.percent = s_status.present ? batteryPercent(mv) : 0;
    const bool external = s_source.add(mv);
    s_status.externalPower = !s_status.present || external;
}
} // namespace

BatteryStatus getBatteryStatus() {
    std::lock_guard<std::mutex> lock(s_mutex);
    const uint32_t now = millis();
    if (!s_sampled || now - s_lastSampleMs >= SAMPLE_PERIOD_MS) {
        sample();
        s_sampled = true;
        s_lastSampleMs = now;
    }
    return s_status;
}

#else

BatteryStatus getBatteryStatus() { return {}; }

#endif
