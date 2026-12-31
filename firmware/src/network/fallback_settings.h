// haven-io (security note F5g): settings of the fallback setup network brought back into their
// range (user_config.h). Before, any number was saved: 0 boot retries skipped the saved Wi-Fi and
// opened the setup network at every start. Without hardware: tested on the PC.
#ifndef FALLBACK_SETTINGS_H
#define FALLBACK_SETTINGS_H

#include <algorithm>
#include <cstdint>
#include "user_config.h"

inline uint16_t clampFallbackRetries(long value) {
    return static_cast<uint16_t>(std::clamp<long>(value, FALLBACK_RETRIES_MIN, FALLBACK_RETRIES_MAX));
}

inline uint16_t clampFallbackTimeout(long seconds) {
    return static_cast<uint16_t>(std::clamp<long>(seconds, FALLBACK_TIMEOUT_MIN_S, FALLBACK_TIMEOUT_MAX_S));
}

#endif  // FALLBACK_SETTINGS_H
