// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : vieux code en commentaire retiré.
// Modifié par sqidram (2026) pour Haven-io : fonctions jamais appelées et code en commentaire retirés.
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
 */

#include "radio/ticker_us.h"

namespace TimersUS {
    TickerUsESP32::TickerUsESP32() : _timer(nullptr) {
    }

    TickerUsESP32::~TickerUsESP32() {
        detach();
    }

    void TickerUsESP32::_attach_ms(uint32_t milliseconds, bool repeat, callback_with_arg_t callback, uint32_t arg) {

        esp_timer_create_args_t _timerConfig;
        _timerConfig.arg = reinterpret_cast<void *>(arg);
        _timerConfig.callback = callback;
        // Use ISR dispatch method so callbacks run in the hardware timer context
        _timerConfig.dispatch_method = ESP_TIMER_TASK;
        _timerConfig.skip_unhandled_events = true;
        _timerConfig.name = "TickerMsESP32";
        if (_timer) {
            ESP_ERROR_CHECK(esp_timer_stop(_timer));
            ESP_ERROR_CHECK(esp_timer_delete(_timer));
        }
        ESP_ERROR_CHECK(esp_timer_create(&_timerConfig, &_timer));
        if (repeat) {
            ESP_ERROR_CHECK(esp_timer_start_periodic(_timer, milliseconds * 1000ULL));
        }
        else {
            ESP_ERROR_CHECK(esp_timer_start_once(_timer, milliseconds * 1000ULL));
        }
    }

    void TickerUsESP32::detach() {
        if (_timer) {
            ESP_ERROR_CHECK(esp_timer_stop(_timer));
            ESP_ERROR_CHECK(esp_timer_delete(_timer));
            _timer = nullptr;
        }
    }

}

