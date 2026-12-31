// Modified by sqidram (2026) for Haven-io: Haven-io symbol on the screen; remote name returned by copy (invalid pointer); file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): fork names taken from user_config.h, old commented-out code removed, sqidram logo instead of the MiOpen.IO logo.
// Modified by sqidram (2026) for Haven-io (audit): address shown with the saved name (B5).
// Modified by sqidram (2026) for Haven-io (audit, architecture): messages through the log API.
// Modified by sqidram (2026) for Haven-io: information pages (blinds, status with battery, radio signals, one page per blind and per remote) shown in turn; accents converted for the screen; screensaver replaced by a small shift of the picture.
// Modified by sqidram (2026) for Haven-io: opening and closing times on the blind page.
// Modified by sqidram (2026) for Haven-io: screen asleep while the board saves its battery (setDisplayAsleep).
// Modified by sqidram (2026) for Haven-io: unambiguous blind position ("closed", "45% open"), "Plugged in" line.
// Modified by sqidram (2026) for Haven-io: page control from the web interface (previous, next, hold, loop).
// Modified by sqidram (2026) for Haven-io: bitmaps written 0b... (Arduino 3 deprecates the B... constants).
// Modified by sqidram (2026) for Haven-io: smaller display task stack.
/*
   Copyright (c) 2024. CRIDP https://github.com/cridp

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

           http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
 
   Modified by sqidram (2026) for Haven-io: renaming and removal of the original project's services.
*/
#include "user_config.h"
#if defined(SSD1306_DISPLAY)
#include "display/oled.h"
#include "core/battery.h"
#include "core/console.h"
#include "core/log_buffer.h"
#include "core/nvs.h"
#include "devices/heard_devices.h"
#include "devices/remote_1w.h"
#include "devices/remote_map.h"
#include "display/page_picker.h"
#include "display/text_scroller.h"
#include "network/wifi_connection.h"
#include "protocol/iohc_crypto.h"
#include <WiFi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mutex>

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RST);
DisplayBuffer displayBuffer;
SemaphoreHandle_t displayBufferMutex = xSemaphoreCreateMutex();
TaskHandle_t displayTaskHandle = nullptr;
std::chrono::time_point<std::chrono::system_clock> startTime;
std::atomic<int64_t> lastEventTime{0};   // esp_timer_get_time() of the last radio event shown
std::atomic<bool> displayEnabled{true};
// Power saving on battery (core/power_saver): screen off, the user setting is kept.
std::atomic<bool> displayAsleep{false};
// The pages read the blinds and remotes: only once setup() has loaded them from the file system
// (asking for them earlier would create them before LittleFS is mounted, with empty lists).
std::atomic<bool> devicesReady{false};
void displayTask(void *);

const int MILLIS_BETWEEN_DISPLAY_UPDATE_SLOW = 1000;  // pages: positions and signals change
const int MILLIS_BETWEEN_DISPLAY_UPDATE_FAST = 100;   // event lines scroll
const int PAGE_SECONDS = 5;          // each information page stays 5 s
// Page shown, and its control from the web interface (previous, next, hold, loop).
std::mutex s_pageMutex;
PagePicker s_pagePicker(PAGE_SECONDS);
std::vector<std::string> s_pageTitles;  // titles of the pages last drawn
const int EVENT_SECONDS = 8;         // a radio event stays on screen 8 s, then the pages come back
const int CHARS_PER_LINE = SCREEN_WIDTH / 6;  // 5-pixel characters + 1 pixel space: 21
const int BODY_TOP = 15;             // below the 12-pixel header
const int LINE_HEIGHT = 8;
const int BODY_LINES = 5;            // 15..54; the footer is at 56
const int ROWS_PER_PAGE = BODY_LINES - 1;  // the first line is the page title
const int FOOTER_TOP = 56;

// Haven-io: product symbol (house: roof + sqidram plate + dot), 11x12 pixels in a 16x12 grid.
// The MiOpen.IO logo (CC BY-NC-ND licence) is no longer used.
const uint8_t PROGMEM havenLogo[] =
{
    0b00000100, 0b00000000,   // .....#.....
    0b00001110, 0b00000000,   // ....###....
    0b00011111, 0b00000000,   // ...#####...
    0b00111111, 0b10000000,   // ..#######..
    0b01111111, 0b11000000,   // .#########.
    0b01111111, 0b11000000,   // .#########.
    0b00000000, 0b00000000,   // ...........
    0b00111111, 0b00000000,   // ..######...
    0b01111111, 0b00000000,   // .#######...
    0b01111111, 0b01100000,   // .#######.##
    0b01111111, 0b01100000,   // .#######.##
    0b00111110, 0b00000000,   // ..#####....
};

const uint8_t PROGMEM wifiIcons[4][7] = {
    {
        0b00000000,
        0b00000000,
        0b00000000,
        0b00000000,
        0b00000000,
        0b00000000,
        0b11011011,
    }, // 3 empty bars
    {
        0b00000000,
        0b00000000,
        0b00000000,
        0b00000000,
        0b11000000,
        0b11000000,
        0b11011011,
    }, // first bar filled
    {
        0b00000000,
        0b00000000,
        0b00011000,
        0b00011000,
        0b11011000,
        0b11011000,
        0b11011011,
    }, // first two filled
    {
        0b00000011,
        0b00000011,
        0b00011011,
        0b00011011,
        0b11011011,
        0b11011011,
        0b11011011,
    }, // all three filled
};

const uint8_t PROGMEM mqttIcons[3][2*7] = {
     {
        0b00111000, 0b11100000,
        0b01100000, 0b00110000,
        0b11000000, 0b00011000,
        0b01100000, 0b00110000,
        0b00111000, 0b11100000,
    }, // empty chain ends
    {
        0b00111000, 0b11100000,
        0b01100000, 0b00110000,
        0b11001111, 0b10011000,
        0b01100000, 0b00110000,
        0b00111000, 0b11100000,
    }, // filled chain ends
    {
        0b00011100, 0b00111000,
        0b01100011, 0b00001100,
        0b11000000, 0b00001100,
        0b11000011, 0b00011000,
        0b01110000, 0b11100000,
    }, // broken chain ends
};

int mqttStatusToIconIndex() {
    switch (mqttStatus) {
    case ConnState::Connecting:
        return 0;
    case ConnState::Connected:
        return 1;
    case ConnState::Disconnected:
        return 2;
    };
    return 2;
}

// haven-io: bolt (5x7), drawn next to the battery outline while the board is plugged in.
const uint8_t PROGMEM boltIcon[] = {
    0b00010000,
    0b00100000,
    0b01100000,
    0b11111000,
    0b00110000,
    0b00100000,
    0b01000000,
};

const bool fast = true;
const bool slow = false;
std::atomic<bool> timerIsFast{false};

// The picture moves by 0 to 2 pixels at each page change: no pixel stays lit for days
// (OLED burn-in), without a screensaver hiding the information.
int s_shift = 0;

// Last critical message (for example "No file system"): stays on screen until restart.
std::string s_alertMessage;
std::string s_alertDetail;

static void notifyDisplayTask() {
    if (displayTaskHandle != nullptr) {
        xTaskNotifyGive(displayTaskHandle);
    }
}

void setTimerSpeed(bool needsFast) {
    if (needsFast != timerIsFast) {
        timerIsFast = needsFast;
        notifyDisplayTask();
    }
}

bool initDisplay() {
    bool enabled = true;
    if (nvs_read_bool(NVS_KEY_DISPLAY_ENABLED, enabled)) {
        displayEnabled = enabled;
    }

    Wire.begin(OLED_SDA, OLED_SCL);
    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
        return false;
    }
    display.cp437(true);  // real code page 437: accented letters (see toScreenText)

    // haven-io: 6144 bytes (was 8192): drawing a page uses ~3.1 KB (measured on the LilyGo T3).
    if (xTaskCreatePinnedToCore(displayTask, "DisplayTask", 6144, nullptr, 1,
                                &displayTaskHandle, tskNO_AFFINITY) != pdPASS) {
        logError("Failed to create display task");
        return false;
    }

    startTime = std::chrono::system_clock::now();
    xTaskNotifyGive(displayTaskHandle);

    return true;
}

int getSecondsSince(std::chrono::time_point<std::chrono::system_clock> &time) {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now() - time).count();
}

int getSecondsSinceStart() {
    return getSecondsSince(startTime);
}

// UTF-8 (names typed in the web interface) to the screen font (code page 437): the
// accented letters of the 5 interface languages; any other character becomes "?".
std::string toScreenText(const std::string &text) {
    static const struct { uint16_t code; char glyph; } letters[] = {
        {0xE9, '\x82'}, {0xE8, '\x8A'}, {0xEA, '\x88'}, {0xEB, '\x89'}, {0xE0, '\x85'}, {0xE2, '\x83'},
        {0xE4, '\x84'}, {0xE7, '\x87'}, {0xEE, '\x8C'}, {0xEF, '\x8B'}, {0xF4, '\x93'}, {0xF6, '\x94'},
        {0xF9, '\x97'}, {0xFB, '\x96'}, {0xFC, '\x81'}, {0xC9, '\x90'}, {0xC7, '\x80'}, {0xC4, '\x8E'},
        {0xD6, '\x99'}, {0xDC, '\x9A'}, {0xDF, '\xE1'}, {0xEC, '\x8D'}, {0xF2, '\x95'}, {0xE1, '\xA0'},
        {0xED, '\xA1'}, {0xF3, '\xA2'}, {0xFA, '\xA3'},
    };
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<uint8_t>(text[i]);
        if (c < 0x80) {
            out += static_cast<char>(c);
            continue;
        }
        char glyph = '?';
        if ((c & 0xE0) == 0xC0 && i + 1 < text.size()) {  // 2-byte UTF-8 sequence
            const uint16_t code = ((c & 0x1F) << 6) | (static_cast<uint8_t>(text[i + 1]) & 0x3F);
            for (const auto &l : letters) {
                if (l.code == code) glyph = l.glyph;
            }
        }
        // skip the continuation bytes of the sequence
        while (i + 1 < text.size() && (static_cast<uint8_t>(text[i + 1]) & 0xC0) == 0x80) ++i;
        out += glyph;
    }
    return out;
}

// Returns a copy: the old pointer to a temporary string was no longer valid after the return.
std::string getRemoteName(const uint8_t *remote, const char *name) {
    if (name) return name;

    const auto *entry = IOHC::iohcRemoteMap::getInstance()->find(remote);
    if (entry) return entry->name;

    return bytesToHexString(remote, 3);
}

void display1WAction(const uint8_t *remote, const char *action, const char *dir, const char *name) {
    displayCustomMessage(format("%s: %s", dir, getRemoteName(remote, name).c_str()).c_str(), action);
}

void display1WPosition(const uint8_t *remote, float position, const char *name) {
    displayCustomMessage(getRemoteName(remote, name).c_str(), format("%d%%", static_cast<int>(position)).c_str());
}

void displayCustomMessage(const char* message, const char* status) {
    if (!displayEnabled) {
        return;
    }

    xSemaphoreTake(displayBufferMutex, portMAX_DELAY);
    displayBuffer.addLine(toScreenText(message), toScreenText(status ? status : ""));
    xSemaphoreGive(displayBufferMutex);

    lastEventTime = esp_timer_get_time();
    setTimerSpeed(fast);
    notifyDisplayTask();
}

void setDisplayDevicesReady() {
    devicesReady = true;
    notifyDisplayTask();
}

void displayAlert(const char *message, const char *detail) {
    xSemaphoreTake(displayBufferMutex, portMAX_DELAY);
    s_alertMessage = toScreenText(message);
    s_alertDetail = toScreenText(detail ? detail : "");
    xSemaphoreGive(displayBufferMutex);
    notifyDisplayTask();
}

void clearDisplayMessages() {
    xSemaphoreTake(displayBufferMutex, portMAX_DELAY);
    displayBuffer.clear();
    xSemaphoreGive(displayBufferMutex);

    lastEventTime = 0;  // back to the information pages
    setTimerSpeed(slow);
}

void updateDisplayStatus() {
    if (!displayEnabled) {
        return;
    }
    notifyDisplayTask();
}

bool isDisplayEnabled() {
    return displayEnabled;
}

void displayPageAction(DisplayPageAction action) {
    const int now = getSecondsSinceStart();
    {
        std::lock_guard<std::mutex> lock(s_pageMutex);
        switch (action) {
            case DisplayPageAction::Previous: s_pagePicker.previous(now); break;
            case DisplayPageAction::Next: s_pagePicker.next(now); break;
            case DisplayPageAction::Hold: s_pagePicker.hold(now); break;
            case DisplayPageAction::Loop: s_pagePicker.loop(now); break;
        }
    }
    notifyDisplayTask();  // drawn at once
}

DisplayPageState getDisplayPage() {
    std::lock_guard<std::mutex> lock(s_pageMutex);
    DisplayPageState state;
    state.count = static_cast<int>(s_pageTitles.size());
    state.held = s_pagePicker.held();
    if (state.count > 0) {
        state.index = s_pagePicker.current(getSecondsSinceStart(), state.count);
        state.title = s_pageTitles[state.index];
    }
    return state;
}

void setDisplayAsleep(bool asleep) {
    if (asleep != displayAsleep.exchange(asleep)) notifyDisplayTask();
}

void setDisplayEnabled(bool enabled) {
    if (enabled == displayEnabled) {
        return;
    }

    displayEnabled = enabled;
    nvs_write_bool(NVS_KEY_DISPLAY_ENABLED, enabled);

    if (!enabled) {
        xSemaphoreTake(displayBufferMutex, portMAX_DELAY);
        displayBuffer.clear();
        xSemaphoreGive(displayBufferMutex);
    }
    setTimerSpeed(slow);
    notifyDisplayTask();
}

// ---- Header and footer ----

void drawLogo(int x, int y) {
    // Haven-io logo is 16x12 (11 pixels used)
    display.drawBitmap(x+1, y+1, havenLogo, 16, 12, SSD1306_WHITE);
    display.setCursor(x+16, y+3);
    display.print(OLED_TITLE);
}

// Battery outline 10x7 with a 1-pixel tip, filled by level; the bolt on its left when plugged in.
void drawBattery(int x, int y, const BatteryStatus &battery) {
    display.drawRect(x, y, 10, 7, SSD1306_WHITE);
    display.drawFastVLine(x + 10, y + 2, 3, SSD1306_WHITE);
    const int fill = (battery.percent * 8 + 50) / 100;  // 0..8 pixels inside
    if (fill > 0) display.fillRect(x + 1, y + 1, fill, 5, SSD1306_WHITE);
    if (battery.externalPower) display.drawBitmap(x - 7, y, boltIcon, 8, 7, SSD1306_WHITE);
}

void drawHeader(const BatteryStatus &battery) {
    drawLogo(s_shift, 0);

    // wifi icon is 8x7, at the right edge (shift only to the left: it must stay on screen)
    const int right = 127 - (2 - s_shift);
#if defined(MQTT)
    // mqtt icon is 16x5 (including 3 pixels space, so adding 1 extra for a reasonable space)
    const auto mqttIcon = mqttIcons[mqttStatusToIconIndex()];
    display.drawBitmap(right-8-1-16, 5, mqttIcon, 16, 5, SSD1306_WHITE);
#endif // MQTT

    const auto wifiIcon = wifiIcons[min(wifiStatus.signalStrengthPercent.load(), 99) / 25];
    display.drawBitmap(right-8, 3, wifiIcon, 8, 7, SSD1306_WHITE);

    if (battery.measured && battery.present) {
        drawBattery(right-8-1-16-12, 3, battery);
    }
}

void drawFooter(int page, int pageCount) {
    if (wifiStatus.connectionStatus == ConnState::Connected) {
        display.setCursor(s_shift + 1, FOOTER_TOP);
        // every 10 seconds alternate between url and ip
        if (getSecondsSinceStart() / 10 % 2 == 0) {
            display.printf("%s.local", deviceHostname().c_str());  // haven-io (audit B5): saved name
        } else {
            display.printf("%s", WiFi.localIP().toString().c_str());
        }
    }
    if (pageCount > 1) {
        char number[24];
        snprintf(number, sizeof(number), "%d/%d", page + 1, pageCount);
        display.setCursor(s_shift + (CHARS_PER_LINE - static_cast<int>(strlen(number))) * 6, FOOTER_TOP);
        display.print(number);
    }
}

// ---- Information pages ----

struct Page {
    std::string title;
    std::vector<std::pair<std::string, std::string>> rows;  // left text, right text
};

// "12s", "5m", "3h", "2d": time since an event, in 3 characters at most.
std::string ageText(int64_t sinceUs) {
    const int64_t seconds = (esp_timer_get_time() - sinceUs) / 1000000LL;
    char text[16];
    if (seconds < 60) snprintf(text, sizeof(text), "%ds", static_cast<int>(seconds));
    else if (seconds < 3600) snprintf(text, sizeof(text), "%dm", static_cast<int>(seconds / 60));
    else if (seconds < 86400) snprintf(text, sizeof(text), "%dh", static_cast<int>(seconds / 3600));
    else snprintf(text, sizeof(text), "%dd", static_cast<int>(seconds / 86400));
    return text;
}

// The number is how much the blind is open (as in Home Assistant): "closed", "open", "45% open",
// "45% open\x18" (opening), "45% open\x19" (closing). Before, "0% closed" read as "open".
std::string blindStateText(const IOHC::iohcRemote1W::remote &r) {
    const float position = r.positionTracker.getPosition();
    using Movement = IOHC::iohcRemote1W::remote::Movement;
    const bool moving = r.movement == Movement::Opening || r.movement == Movement::Closing;
    if (!moving && position >= 99.5f) return "open";
    if (!moving && position <= 0.5f) return "closed";
    std::string text = format("%d%% open", static_cast<int>(position + 0.5f));
    if (r.movement == Movement::Opening) text += '\x18';
    if (r.movement == Movement::Closing) text += '\x19';
    return text;
}

std::string remoteNameOf(const IOHC::address node, const std::vector<IOHC::iohcRemoteMap::entry> &map) {
    for (const auto &e : map) {
        if (memcmp(e.node, node, sizeof(IOHC::address)) == 0) return e.name;
    }
    return bytesToHexString(node, sizeof(IOHC::address));
}

// Adds rows in pages of ROWS_PER_PAGE, "title" on each one.
void addPaged(std::vector<Page> &pages, const std::string &title,
              const std::vector<std::pair<std::string, std::string>> &rows) {
    for (size_t i = 0; i < rows.size(); i += ROWS_PER_PAGE) {
        Page page{title, {}};
        for (size_t j = i; j < rows.size() && j < i + ROWS_PER_PAGE; ++j) page.rows.push_back(rows[j]);
        pages.push_back(page);
    }
}

std::vector<Page> buildPages(const BatteryStatus &battery) {
    const auto blinds = IOHC::iohcRemote1W::getInstance()->getRemotes();
    const auto map = IOHC::iohcRemoteMap::getInstance()->getEntries();
    const auto heard = IOHC::getHeardDevices();
    std::vector<Page> pages;

    // 1. All the blinds
    std::vector<std::pair<std::string, std::string>> rows;
    for (const auto &r : blinds) rows.emplace_back(r.name, blindStateText(r));
    if (rows.empty()) rows.emplace_back("No blind yet", "");
    addPaged(pages, "Blinds", rows);

    // 2. Status: network, MQTT, battery
    rows.clear();
    if (wifiStatus.connectionStatus == ConnState::Connected) {
        rows.emplace_back("Wi-Fi", format("%d dBm %d%%", wifiStatus.rssi.load(), wifiStatus.signalStrengthPercent.load()));
    } else {
        rows.emplace_back("Wi-Fi", "offline");
    }
#if defined(MQTT)
    rows.emplace_back("MQTT", mqttStatus == ConnState::Connected ? "connected"
                            : mqttStatus == ConnState::Connecting ? "connecting" : "offline");
#endif
    if (!battery.measured) {
        rows.emplace_back("Battery", "not measured");
    } else if (!battery.present) {
        rows.emplace_back("Battery", "none");
    } else {
        rows.emplace_back("Battery", format("%d%% %d.%02d V", battery.percent, battery.millivolts / 1000,
                                            battery.millivolts % 1000 / 10));
        rows.emplace_back("Plugged in", battery.externalPower ? "yes (estimate)" : "no");
    }
    addPaged(pages, "Status", rows);

    // 3. Radio signal of every device heard
    rows.clear();
    for (const auto &h : heard) {
        rows.emplace_back(remoteNameOf(h.node, map),
                          (h.rssi ? format("%d dBm ", h.rssi) : std::string()) + ageText(h.lastHeardUs));
    }
    if (rows.empty()) rows.emplace_back("Nothing heard yet", "");
    addPaged(pages, "Radio signal", rows);

    // 4. One page per blind
    for (const auto &r : blinds) {
        Page page{r.name, {}};
        page.rows.emplace_back("Address", bytesToHexString(r.node, sizeof(r.node)));
        page.rows.emplace_back("Position", blindStateText(r));
        page.rows.emplace_back("Up/down", format("%u/%u s", static_cast<unsigned>(r.travelTime),
                                                 static_cast<unsigned>(r.travelTimeDown)));
        std::string remotes;
        for (const auto &e : map) {
            if (std::find(e.devices.begin(), e.devices.end(), r.description) != e.devices.end()) {
                remotes += (remotes.empty() ? "" : ", ") + e.name;
            }
        }
        page.rows.emplace_back("Remote", remotes.empty() ? "none" : remotes);
        pages.push_back(page);
    }

    // 5. One page per remote
    for (const auto &e : map) {
        Page page{e.name, {}};
        page.rows.emplace_back("Address", bytesToHexString(e.node, sizeof(e.node)));
        const auto h = std::find_if(heard.begin(), heard.end(), [&](const IOHC::HeardDevice &d) {
            return memcmp(d.node, e.node, sizeof(IOHC::address)) == 0;
        });
        if (h == heard.end()) {
            page.rows.emplace_back("Signal", "not heard yet");
        } else {
            page.rows.emplace_back("Signal", h->rssi ? format("%d dBm", h->rssi) : "?");
            page.rows.emplace_back("Last", h->action + " " + ageText(h->lastHeardUs));
        }
        std::string linked;
        for (const auto &desc : e.devices) {
            const auto b = std::find_if(blinds.begin(), blinds.end(),
                                        [&](const IOHC::iohcRemote1W::remote &r) { return r.description == desc; });
            linked += (linked.empty() ? "" : ", ") + (b != blinds.end() ? b->name : desc);
        }
        page.rows.emplace_back("Blinds", linked.empty() ? "none" : linked);
        pages.push_back(page);
    }
    return pages;
}

// Title on a white bar, then left/right rows cut to the screen width.
void drawPage(const Page &page) {
    const std::string title = toScreenText(page.title).substr(0, CHARS_PER_LINE);
    display.fillRect(0, BODY_TOP - 1, SCREEN_WIDTH, LINE_HEIGHT + 1, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setCursor(s_shift + 1, BODY_TOP);
    display.print(title.c_str());
    display.setTextColor(SSD1306_WHITE);

    int y = BODY_TOP + LINE_HEIGHT + 1;
    for (const auto &row : page.rows) {
        std::string right = toScreenText(row.second).substr(0, CHARS_PER_LINE);
        const int room = CHARS_PER_LINE - static_cast<int>(right.size()) - (right.empty() ? 0 : 1);
        std::string left = toScreenText(row.first);
        if (static_cast<int>(left.size()) > room) left = left.substr(0, std::max(room, 0));
        display.setCursor(s_shift, y);
        display.print(left.c_str());
        display.setCursor(s_shift + (CHARS_PER_LINE - static_cast<int>(right.size())) * 6, y);
        display.print(right.c_str());
        y += LINE_HEIGHT;
    }
}

// Radio events (frames, positions while moving), as before.
bool drawEvents() {
    xSemaphoreTake(displayBufferMutex, portMAX_DELAY);
    const auto lines = displayBuffer.getTextToDisplay(CHARS_PER_LINE, BODY_LINES);
    xSemaphoreGive(displayBufferMutex);
    int y = BODY_TOP;
    for (auto &line : lines) {
        display.setCursor(s_shift, y);
        display.print(line.c_str());
        y += LINE_HEIGHT;
    }
    return !lines.empty();
}

void drawScreen() {
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);

    const BatteryStatus battery = getBatteryStatus();
    std::vector<Page> pages;
    if (devicesReady) {
        pages = buildPages(battery);
    } else {
        pages.push_back(Page{"Starting", {}});
    }

    xSemaphoreTake(displayBufferMutex, portMAX_DELAY);
    if (!s_alertMessage.empty()) {
        pages.insert(pages.begin(), Page{"Warning", {{s_alertMessage, ""}, {s_alertDetail, ""}}});
    }
    xSemaphoreGive(displayBufferMutex);

    const int pageCount = static_cast<int>(pages.size());
    const int now = getSecondsSinceStart();
    int page = 0;
    {
        std::lock_guard<std::mutex> lock(s_pageMutex);
        page = s_pagePicker.current(now, pageCount);
        s_pageTitles.clear();
        for (const auto &p : pages) s_pageTitles.push_back(p.title);
    }
    s_shift = now / PAGE_SECONDS % 3;  // moves the text a little against burn-in

    drawHeader(battery);

    const bool recentEvent = (esp_timer_get_time() - lastEventTime.load()) / 1000000LL < EVENT_SECONDS;
    if (recentEvent && drawEvents()) {
        drawFooter(0, 0);
        return;
    }
    setTimerSpeed(slow);
    drawPage(pages[page]);
    drawFooter(page, pageCount);
}

void displayTask(void *) {
    bool taskDisplayOn = true;
    while (true) {
        const TickType_t waitTicks = pdMS_TO_TICKS(timerIsFast ? MILLIS_BETWEEN_DISPLAY_UPDATE_FAST
                                                               : MILLIS_BETWEEN_DISPLAY_UPDATE_SLOW);
        ulTaskNotifyTake(pdTRUE, waitTicks);

        if (displayEnabled && !displayAsleep) {
            if (!taskDisplayOn) {
                display.ssd1306_command(SSD1306_DISPLAYON);
                taskDisplayOn = true;
            }
        } else {
            if (taskDisplayOn) {
                display.clearDisplay();
                display.display();
                display.ssd1306_command(SSD1306_DISPLAYOFF);
                taskDisplayOn = false;
            }
            continue;
        }

        display.clearDisplay();
        drawScreen();
        display.display();
    }
}

#endif
