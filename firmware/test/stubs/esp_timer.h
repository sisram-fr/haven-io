// haven-io : horloge factice pour les tests sur PC (le test avance le temps à la main).
#pragma once
#include <stdint.h>
inline int64_t g_fakeTimeUs = 0;
inline int64_t esp_timer_get_time() { return g_fakeTimeUs; }
