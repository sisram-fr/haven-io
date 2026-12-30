// haven-io: power saving on battery (see power_saver.h). The decisions are in
// core/power_save_logic (tested on the PC); this file applies them to the Wi-Fi and the screen.
#include "core/power_saver.h"
#include "core/battery.h"
#include "core/log_buffer.h"
#include "core/nvs.h"
#include "core/power_save_logic.h"
#include "display/oled.h"
#include "user_config.h"
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_wifi.h>

namespace {
constexpr uint32_t POWER_SAVE_CHECK_MS = 5000;  // battery checked every 5 s
// Wi-Fi transmit power: normal, and while saving (lower range, about 8 dB less).
constexpr wifi_power_t WIFI_POWER_NORMAL = WIFI_POWER_19_5dBm;
constexpr wifi_power_t WIFI_POWER_SAVING = WIFI_POWER_11dBm;

std::atomic<bool> s_enabled{true};
std::atomic<bool> s_active{false};  // read by the web server and MQTT tasks
uint32_t s_lastCheckMs = 0;
PowerSaveLogic s_logic;             // loop() task only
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
    const bool homeWifi = WiFi.getMode() == WIFI_STA && WiFi.isConnected();
    const PowerSaveDecision d = s_logic.update(s_enabled, battery, homeWifi, now, LOW_BATTERY_PERCENT);

    if (d.batteryBecameLow) {
        logWarning("Battery low: %u%%, plug the board in", static_cast<unsigned>(battery.percent));
    }
    if (d.activeChanged) {
        s_active = d.active;
        logInfo("%s", d.active ? "Power saving on (battery)" : "Power saving off");
    }
    if (d.applyWifi) {
        esp_wifi_set_ps(d.wifiSaving ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
        WiFi.setTxPower(d.wifiSaving ? WIFI_POWER_SAVING : WIFI_POWER_NORMAL);
    }
    setDisplayAsleep(d.screenAsleep);
}
