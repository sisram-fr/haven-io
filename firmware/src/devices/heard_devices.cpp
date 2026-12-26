// haven-io: devices heard on the radio (see heard_devices.h).
#include "devices/heard_devices.h"

#include <esp_timer.h>
#include <algorithm>
#include <cstring>
#include <mutex>

namespace IOHC {
    namespace {
        // Radio noise can look like frames from random addresses: the list is bounded,
        // the device heard the longest time ago makes room.
        constexpr size_t MAX_HEARD_DEVICES = 16;
        constexpr int64_t SAME_PRESS_US = 1500000;  // frames closer than this: one press

        std::mutex s_mutex;
        std::vector<HeardDevice> s_devices;
    }

    bool recordHeard(const address node, int16_t rssi, const std::string &action, bool known) {
        std::lock_guard<std::mutex> lock(s_mutex);
        const int64_t now = esp_timer_get_time();
        auto it = std::find_if(s_devices.begin(), s_devices.end(), [&](const HeardDevice &d) {
            return memcmp(d.node, node, sizeof(address)) == 0;
        });
        if (it == s_devices.end()) {
            if (s_devices.size() >= MAX_HEARD_DEVICES) {
                s_devices.erase(std::min_element(s_devices.begin(), s_devices.end(),
                    [](const HeardDevice &a, const HeardDevice &b) { return a.lastHeardUs < b.lastHeardUs; }));
            }
            s_devices.emplace_back();
            it = s_devices.end() - 1;
            memcpy(it->node, node, sizeof(address));
        }
        const bool newPress = it->lastHeardUs == 0 || it->action != action ||
                              now - it->lastHeardUs >= SAME_PRESS_US;
        if (rssi != 0) it->rssi = rssi;  // keep the last measured level
        it->lastHeardUs = now;
        it->action = action;
        it->known = known;
        return newPress;
    }

    std::vector<HeardDevice> getHeardDevices() {
        std::vector<HeardDevice> copy;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            copy = s_devices;
        }
        std::sort(copy.begin(), copy.end(), [](const HeardDevice &a, const HeardDevice &b) {
            return a.lastHeardUs > b.lastHeardUs;
        });
        return copy;
    }
}
