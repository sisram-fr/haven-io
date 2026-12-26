// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: never-used members removed (send_lock, i_preamble, i_payload, LOCKED/ERROR states).
// Modified by sqidram (2026) for Haven-io (audit): recursive send lock (txMutex).
// Modified by sqidram (2026) for Haven-io (audit): never-read _g_payload_millis removed.
// Modified by sqidram (2026) for Haven-io (audit, quality): toggleRxLed(), Arduino.h included, unused macro removed.
// Modified by sqidram (2026) for Haven-io (audit, architecture): singleton pointer removed (local static).
// Modified by sqidram (2026) for Haven-io: signal level read at the preamble (preambleRssi).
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

#ifndef IOHC_RADIO_H
#define IOHC_RADIO_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "core/delegate.h"
#include <cstdint>
#include <queue>

#include "board_config.h"
#include "protocol/iohc_crypto.h"
#include "protocol/iohc_packet.h"

#if defined(RADIO_SX127X)
        #include "radio/sx1276.h"
#endif
#if defined(ESP32)
    #include "radio/ticker_us.h"
#endif

#define SM_GRANULARITY_US               130ULL  // Ticker function frequency in uS (100 minimum) 4 x 26µs = 104
#define SM_PREAMBLE_RECOVERY_TIMEOUT_US 1378 // 12500   // SM_GRANULARITY_US * PREAMBLE_LSB //12500   // Maximum duration in uS of Preamble before reset of receiver
#define DEFAULT_SCAN_INTERVAL_US        13520   // Default uS between frequency changes

/*
    Singleton class to implement an IOHC Radio abstraction layer for controllers.
    Implements all needed functionalities to receive and send packets from/to the air, masking complexities related to frequency hopping
    IOHC timings, async sending and receiving through callbacks, ...
*/
// haven-io (audit, quality): blinks the activity LED on each frame (before: written out 20 times).
inline void toggleRxLed() { digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1); }

namespace IOHC {
    using IohcPacketDelegate = Delegate<bool(iohcPacket *iohc)>;

    class iohcRadio  {
        public:
            static iohcRadio *getInstance();
            virtual ~iohcRadio() = default;
            enum class RadioState : uint8_t {
                IDLE,        ///< Default state: nothing happening
                RX,          ///< Receiving mode
                TX,          ///< Transmitting mode
                PREAMBLE,    ///< Preamble detected
                PAYLOAD      ///< Payload available
            };
            void start(uint8_t num_freqs, uint32_t *scan_freqs, uint32_t scanTimeUs, IohcPacketDelegate rxCallback, IohcPacketDelegate txCallback);
            void send(iohcPacket *packet);
            void send(std::vector<iohcPacket*>&iohcTx);
            static void setRadioState(RadioState newState);
            static const char* radioStateToString(RadioState state);
            volatile static RadioState radioState;
            static void tickerCounter(iohcRadio *radio);
            static volatile bool txComplete;

        private:
            iohcRadio();
            bool receive();
            bool sent(iohcPacket *packet);
            void queueSend(std::vector<iohcPacket*> &iohcTx);
            void startQueuedSend();

            static uint8_t _flags[2];


            volatile uint32_t tickCounter = 0;
            volatile uint32_t preCounter = 0;
            uint8_t preambleRssi = 0;  // haven-io: RegRssiValue read at the start of the frame (0 = not read)
            volatile uint8_t txCounter = 0;
            static void onTxTicker(void *arg);

            uint8_t num_freqs = 0;
            uint32_t *scan_freqs{};
            uint32_t scanTimeUs{};
            uint8_t currentFreqIdx = 0;

        #if defined(ESP32)
            TimersUS::TickerUsESP32 Sender;
        #endif
            iohcPacket *iohc{};

            IohcPacketDelegate rxCB = nullptr;
            IohcPacketDelegate txCB = nullptr;
            std::vector<iohcPacket*> packets2send{};
            std::queue<std::vector<iohcPacket*>> sendQueue{};
            // haven-io (audit E4): send lock (queue, send state and radio writes): MQTT, web,
            // console and the send timer can send at the same time. Recursive, see TxGuard.
            SemaphoreHandle_t txMutex = xSemaphoreCreateRecursiveMutex();
            uint64_t txStartedAtUs = 0;  // haven-io: time of the last send, to detect a stall

    };
}
#endif
