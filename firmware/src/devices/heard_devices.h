// haven-io: the devices heard on the radio (remotes, 2W devices): signal level, last button
// and when. Kept in memory only, for the screen and Home Assistant (unknown devices);
// filled by the frame reception (main.cpp).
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
        bool known = false;        // a linked remote, a 2W device or a discovered one
    };

    // Returns true for a new press: a remote sends the same button several times (repeated
    // frames, several sequence numbers); frames less than 1.5 s apart with the same button
    // are one press.
    bool recordHeard(const address node, int16_t rssi, const std::string &action, bool known);
    std::vector<HeardDevice> getHeardDevices();  // copy, most recent first
}

#endif // HEARD_DEVICES_H
