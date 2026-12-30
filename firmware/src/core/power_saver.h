// haven-io: power saving while the board runs on its battery (boards with BATTERY_ADC_PIN).
// On battery: screen off after POWER_SAVE_SCREEN_DELAY_MS, deeper Wi-Fi sleep (answers up
// to ~0.3 s slower) and lower Wi-Fi transmit power. Back to normal as soon as USB powers
// the board again. The CPU speed and the 868 MHz radio are never changed: orders to the
// blinds keep their range and speed. A battery that becomes low is written to the log.
#ifndef POWER_SAVER_H
#define POWER_SAVER_H

void loadPowerSave();               // reads the setting (NVS), at start-up
bool isPowerSaveEnabled();          // setting: save power when on battery
void setPowerSaveEnabled(bool enabled);
bool isPowerSaveActive();           // the board is saving power right now
void powerSaveTick();               // called from loop(): checks the battery every few seconds

#endif // POWER_SAVER_H
