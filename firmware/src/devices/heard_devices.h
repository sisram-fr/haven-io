// haven-io: the devices heard on the radio (remotes, 2W devices): signal level, last button
// and when. Kept in memory only, for the screen; filled by the frame reception (main.cpp).
#ifndef HEARD_DEVICES_H
#define HEARD_DEVICES_H

#include "protocol/iohc_packet.h"

#include <stdint.h>
#include <string>
#include <vector>

namespace IOHC {
    struct HeardDevice {
        address node{};
        int16_t rssi = 0;          // dBm of the last frame (0: not measured)
        int64_t lastHeardUs = 0;   // esp_timer_get_time() of the last frame
        std::string action;        // last button ("close"…) or command ("cmd 20")
    };

    void recordHeard(const address node, int16_t rssi, const std::string &action);
    std::vector<HeardDevice> getHeardDevices();  // copy, most recent first
}

#endif // HEARD_DEVICES_H
