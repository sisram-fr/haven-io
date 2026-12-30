// haven-io: power saving on battery (see power_saver.h).
#include "core/power_saver.h"
#include "core/battery.h"
#include "core/log_buffer.h"
#include "core/nvs.h"
#include "display/oled.h"
#include "user_config.h"
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_wifi.h>

namespace {
constexpr uint32_t POWER_SAVE_CHECK_MS = 5000;          // battery checked every 5 s
constexpr uint32_t POWER_SAVE_SCREEN_DELAY_MS = 30000;  // screen off after 30 s on battery
// Wi-Fi transmit power: normal, and while saving (lower range, about 8 dB less).
constexpr wifi_power_t WIFI_POWER_NORMAL = WIFI_POWER_19_5dBm;
constexpr wifi_power_t WIFI_POWER_SAVING = WIFI_POWER_11dBm;

std::atomic<bool> s_enabled{true};
std::atomic<bool> s_active{false};
uint32_t s_lastCheckMs = 0;
uint32_t s_onBatterySinceMs = 0;
bool s_batteryLow = false;  // warned once in the log when it becomes low
// Wi-Fi settings applied: unknown after a disconnection (a restarted Wi-Fi starts again
// with its defaults), so they are applied again once connected.
enum class WifiSaving { Unknown, Off, On };
WifiSaving s_wifiSaving = WifiSaving::Unknown;

void applyWifiSaving(bool saving) {
    const WifiSaving wanted = saving ? WifiSaving::On : WifiSaving::Off;
    if (wanted == s_wifiSaving) return;
    s_wifiSaving = wanted;
    esp_wifi_set_ps(saving ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
    WiFi.setTxPower(saving ? WIFI_POWER_SAVING : WIFI_POWER_NORMAL);
}
} // namespace

void loadPowerSave() {
    bool enabled = true;
    if (nvs_read_bool(NVS_KEY_POWER_SAVE, enabled)) s_enabled = enabled;
}

bool isPowerSaveEnabled() { return s_enabled; }

void setPowerSaveEnabled(bool enabled) {
    s_enabled = enabled;
    nvs_write_bool(NVS_KEY_POWER_SAVE, enabled);
    s_lastCheckMs = millis() - POWER_SAVE_CHECK_MS;  // applied on the next tick
}

bool isPowerSaveActive() { return s_active; }

void powerSaveTick() {
    const uint32_t now = millis();
    if (now - s_lastCheckMs < POWER_SAVE_CHECK_MS) return;
    s_lastCheckMs = now;

    const BatteryStatus battery = getBatteryStatus();
    const bool low = batteryLow(battery, LOW_BATTERY_PERCENT);
    if (low != s_batteryLow) {
        s_batteryLow = low;
        if (low) logWarning("Battery low: %u%%, plug the board in", static_cast<unsigned>(battery.percent));
    }

    const bool save = s_enabled && runsOnBattery(battery);
    if (save != s_active) {
        s_active = save;
        s_onBatterySinceMs = now;
        logInfo("%s", save ? "Power saving on (battery)" : "Power saving off");
    }
    // Only while connected to the home network (station mode): the setup network
    // (access point) is left alone.
    if (WiFi.getMode() == WIFI_STA && WiFi.isConnected()) applyWifiSaving(save);
    else s_wifiSaving = WifiSaving::Unknown;
    setDisplayAsleep(save && now - s_onBatterySinceMs >= POWER_SAVE_SCREEN_DELAY_MS);
}
