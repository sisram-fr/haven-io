// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: radio send time over the last hour (see tx_airtime.h).
#include "radio/tx_airtime.h"
#include "core/log_buffer.h"
#include "user_config.h"
#include <atomic>
#include <esp_timer.h>

namespace IOHC {
    namespace {
        // One slot per minute of the last hour: the minute it counts and the time sent.
        constexpr uint32_t SLOTS = 60;
        std::atomic<uint32_t> s_slotMinute[SLOTS];
        std::atomic<uint32_t> s_slotUs[SLOTS];

        uint32_t currentMinute() { return static_cast<uint32_t>(esp_timer_get_time() / 60000000LL); }
    }

    void recordTxAirtime(uint32_t airtimeUs) {
        const uint32_t minute = currentMinute();
        const uint32_t slot = minute % SLOTS;
        if (s_slotMinute[slot].exchange(minute) != minute) {
            s_slotUs[slot].store(0);  // slot of an older hour: start again
        }
        s_slotUs[slot].fetch_add(airtimeUs);
    }

    uint32_t txAirtimeLastHourMs() {
        const uint32_t minute = currentMinute();
        uint64_t totalUs = 0;
        for (uint32_t i = 0; i < SLOTS; i++) {
            if (minute - s_slotMinute[i].load() < SLOTS) totalUs += s_slotUs[i].load();
        }
        return static_cast<uint32_t>(totalUs / 1000);
    }

    bool txAirtimeAllowsScan() {
        constexpr uint32_t limitMs = 3600UL * 1000UL * TX_AIRTIME_LIMIT_PERCENT / 100UL;
        const uint32_t usedMs = txAirtimeLastHourMs();
        if (usedMs < limitMs) return true;
        logWarning("Scan refused: the radio already sent %u ms in the last hour (limit %u ms, %u %%)",
                   static_cast<unsigned>(usedMs), static_cast<unsigned>(limitMs),
                   static_cast<unsigned>(TX_AIRTIME_LIMIT_PERCENT));
        return false;
    }
}
