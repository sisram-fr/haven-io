// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: radio send time over the last hour. The 868 MHz band allows each device to
// send only a small share of the time (duty cycle, 1 % in most sub-bands). Commands to
// the blinds always go; scans (many frames) are refused once the limit is reached.
#ifndef TX_AIRTIME_H
#define TX_AIRTIME_H

#include <cstdint>

namespace IOHC {
    constexpr uint32_t RADIO_BITRATE = 38400;  // bits per second (io-homecontrol)

    // Time on air of one frame: preamble, 2 sync bytes, length byte, frame, 2 CRC bytes.
    inline uint32_t frameAirtimeUs(uint32_t preambleBytes, uint32_t frameBytes) {
        const uint64_t bits = (preambleBytes + 2 + 1 + frameBytes + 2) * 8ULL;
        return static_cast<uint32_t>(bits * 1000000ULL / RADIO_BITRATE);
    }

    // Called by the radio for each frame sent (send ticker: lock-free).
    void recordTxAirtime(uint32_t airtimeUs);
    // Send time of the last 60 minutes, in milliseconds.
    uint32_t txAirtimeLastHourMs();
    // Below the limit (TX_AIRTIME_LIMIT_PERCENT of an hour): a scan may start. Logs a warning if not.
    bool txAirtimeAllowsScan();
}

#endif // TX_AIRTIME_H
