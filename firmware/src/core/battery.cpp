// haven-io: battery level and charge estimate (see battery.h).
#include "core/battery.h"
#include "board_config.h"

#if defined(BATTERY_ADC_PIN)
#include <Arduino.h>
#include <mutex>

namespace {
constexpr uint32_t SAMPLE_PERIOD_MS = 10000;   // one measurement every 10 s
constexpr int SAMPLES_PER_MEASURE = 16;        // averaged: the ADC is noisy
constexpr size_t TREND_LENGTH = 12;            // 12 x 10 s = the last 2 minutes
constexpr uint16_t MIN_BATTERY_MV = 3000;      // below: no battery (floating input)
constexpr uint16_t ON_USB_MV = 4150;           // charging, or full and kept charged by USB
constexpr uint16_t RISING_MV = 15;             // rise over 2 minutes that means charging

std::mutex s_mutex;
BatteryStatus s_status;
uint32_t s_lastSampleMs = 0;
bool s_sampled = false;
uint16_t s_trend[TREND_LENGTH] = {};
size_t s_trendCount = 0;

uint16_t measureMillivolts() {
    uint32_t sum = 0;
    for (int i = 0; i < SAMPLES_PER_MEASURE; ++i) {
        sum += analogReadMilliVolts(BATTERY_ADC_PIN);
    }
    return static_cast<uint16_t>(sum / SAMPLES_PER_MEASURE * BATTERY_DIVIDER);
}

void sample() {
    const uint16_t mv = measureMillivolts();

    // Oldest value first: the rise is measured over the whole window.
    if (s_trendCount == TREND_LENGTH) {
        for (size_t i = 1; i < TREND_LENGTH; ++i) s_trend[i - 1] = s_trend[i];
        --s_trendCount;
    }
    s_trend[s_trendCount++] = mv;
    const bool rising = s_trendCount > 1 && mv >= s_trend[0] + RISING_MV;

    s_status.measured = true;
    s_status.millivolts = mv;
    s_status.present = mv >= MIN_BATTERY_MV;
    s_status.percent = s_status.present ? batteryPercent(mv) : 0;
    s_status.charging = s_status.present && (mv >= ON_USB_MV || rising);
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
