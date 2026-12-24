// haven-io: fake clock for the unit tests (the test moves time forward by hand).
#pragma once
#include <stdint.h>
inline int64_t g_fakeTimeUs = 0;
inline int64_t esp_timer_get_time() { return g_fakeTimeUs; }
