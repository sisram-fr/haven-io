// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: displayAlert() for a message that must stay.
// Modified by sqidram (2026) for Haven-io: setDisplayAsleep() for power saving on battery.
// Modified by sqidram (2026) for Haven-io: page control from the web interface (displayPageAction).
#ifndef OLED_DISPLAY_H
#define OLED_DISPLAY_H

#include "board_config.h"
#include "user_config.h"
#include <string>

// Page control from the web interface: previous or next page, hold on a page, loop again.
enum class DisplayPageAction { Previous, Next, Hold, Loop };
struct DisplayPageState {
    int index = 0;      // page shown (from 0)
    int count = 0;      // pages shown now (0: not drawn yet, or no screen)
    bool held = false;  // the pages do not loop
    std::string title;
};

#if defined(SSD1306_DISPLAY)
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <IPAddress.h>
#include <stdint.h>

#define OLED_ADDRESS 0x3c
#undef OLED_SDA
#define OLED_SDA     I2C_SDA_PIN
#undef OLED_SCL
#define OLED_SCL     I2C_SCL_PIN
#undef OLED_RST
#define OLED_RST     DISPLAY_OLED_RST_PIN
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

extern Adafruit_SSD1306 display;

bool initDisplay();
void display1WAction(const uint8_t *remote, const char *action, const char *dir, const char *name = nullptr);
void display1WPosition(const uint8_t *remote, float position, const char *name = nullptr);
void displayCustomMessage(const char* message, const char* status = nullptr);
void displayAlert(const char *message, const char *detail = nullptr);  // stays on screen until restart
void clearDisplayMessages();
void setDisplayDevicesReady();  // blinds and remotes loaded: the pages can read them
void updateDisplayStatus();
bool isDisplayEnabled();
void setDisplayEnabled(bool enabled);
void setDisplayAsleep(bool asleep);  // power saving: screen off without changing the setting
void displayPageAction(DisplayPageAction action);
DisplayPageState getDisplayPage();
#else
inline bool initDisplay() { return true; }
inline void display1WAction(const uint8_t *, const char *, const char *, const char * = nullptr) {}
inline void display1WPosition(const uint8_t *, float, const char * = nullptr) {}

inline void updateDisplayStatus() {}
inline void displayCustomMessage(const char*, const char* = nullptr) {}
inline void displayAlert(const char *, const char * = nullptr) {}
inline void clearDisplayMessages() {}
inline void setDisplayDevicesReady() {}
inline bool isDisplayEnabled() { return false; }
inline void setDisplayEnabled(bool) {}
inline void setDisplayAsleep(bool) {}
inline void displayPageAction(DisplayPageAction) {}
inline DisplayPageState getDisplayPage() { return {}; }
#endif


template<typename ... Args>
std::string format(const std::string &format, Args ... args)
{
    char buf[250];
    snprintf(buf, 250, format.c_str(), args ...);
    return std::string(buf);
}


#endif // OLED_DISPLAY_H
