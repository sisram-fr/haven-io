// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): memory leak fixed in sent(), old commented-out code removed.
// Modified by sqidram (2026) for Haven-io (audit): no serial message on every radio state change; received frame freed when there is no callback.
// Modified by sqidram (2026) for Haven-io: lock on the radio send queue,
// Modified by sqidram (2026) for Haven-io (audit, architecture): getInstance() with a local static, messages through the log API.
// transmit safety timeout, callback task stack size.
// Modified by sqidram (2026) for Haven-io: never-compiled or never-called code removed (CC1101 radio, ESP8266, i_preamble, i_payload,
//   never-read RSSI/SNR/AFC measurements, old commented-out send function, send_lock).
// Modified by sqidram (2026) for Haven-io (audit, quality): accurate comments, IRAM_ATTR only on the interrupt path, size printed with %u.
// Modified by sqidram (2026) for Haven-io (audit): received frame bounded by the buffer size.
// Modified by sqidram (2026) for Haven-io (audit): whole send cycle under one recursive lock (start and timer).
// Modified by sqidram (2026) for Haven-io (audit): never-read _g_payload_millis removed.
// Modified by sqidram (2026) for Haven-io: radio interrupt pins declared as inputs (Arduino 3); smaller state machine stack.
// Modified by sqidram (2026) for Haven-io: signal level of each received frame (RegRssiValue at PayloadReady).
// Modified by sqidram (2026) for Haven-io: time on air of each frame sent counted (duty cycle).
// Modified by sqidram (2026) for Haven-io (security notes F3, F5d, F5e): receive handling under the send lock and never during a send, "sent" only on DIO0, radio in standby before a send starts; send queue bounded; preamble lengths named in bytes.
// Modified by sqidram (2026) for Haven-io: no ++ on a volatile counter (deprecated in C++20).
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

#include <esp32-hal-gpio.h>
#include <map>
#include "esp_log.h"
#include <queue>

#include "radio/iohc_radio.h"
#include <utility>
#include "core/log_buffer.h"
#include "radio/tx_airtime.h"
// haven-io (security note F5e): preamble lengths in BYTES (the radio register counts bytes, and
// frameAirtimeUs() too). At 38.4 kbit/s: 1920 bytes = 400 ms (wakes up the 1W receivers),
// 40 bytes = 8 ms (repeats). Before, named *_MS: easy to "fix" by mistake.
static constexpr uint16_t LONG_PREAMBLE_BYTES = 1920;
static constexpr uint16_t SHORT_PREAMBLE_BYTES = 40;
// haven-io (security note F5d): batches waiting to be sent. Each one takes half a second or more
// on air: beyond this, a burst of orders (automation loop) is refused and logged.
static constexpr size_t MAX_SEND_QUEUE = 16;
static constexpr uint8_t RADIO_FIFO_SIZE = 64;  // SX1276 FIFO size in FSK mode (bytes)

namespace IOHC {
    uint8_t iohcRadio::_flags[2] = {0, 0};
    volatile iohcRadio::RadioState iohcRadio::radioState = iohcRadio::RadioState::IDLE;
    volatile bool iohcRadio::txComplete = false;


    TaskHandle_t handle_interrupt;
    TaskHandle_t callbackTask = NULL;
    QueueHandle_t callbackQueue = NULL;
    struct Callback {
        IohcPacketDelegate *callback;
        iohcPacket *packet;
    };

    // haven-io (audit E4): holds the send lock for a scope. Recursive: onTxTicker()
    // calls startQueuedSend() at the end of a send while it holds the lock.
    class TxGuard {
    public:
        explicit TxGuard(SemaphoreHandle_t m) : mutex(m) { xSemaphoreTakeRecursive(mutex, portMAX_DELAY); }
        ~TxGuard() { xSemaphoreGiveRecursive(mutex); }
        TxGuard(const TxGuard &) = delete;
        TxGuard &operator=(const TxGuard &) = delete;
    private:
        SemaphoreHandle_t mutex;
    };


    // Radio task: waits for a notification from the radio interrupt (or a timeout),
    // then runs tickerCounter.
    void handle_interrupt_task(void *pvParameters) {
        static uint32_t thread_notification;
        const TickType_t xMaxBlockTime = pdMS_TO_TICKS(655 * 4); // 218.4 );
        while (true) {
            thread_notification = ulTaskNotifyTake(pdTRUE, xMaxBlockTime/*xNoDelay*/); // Wait for the notification
            if (thread_notification &&
                (iohcRadio::radioState == iohcRadio::RadioState::PAYLOAD ||
                 iohcRadio::radioState == iohcRadio::RadioState::PREAMBLE)) {
                iohcRadio::tickerCounter((iohcRadio *) pvParameters);
            }
        }

    }

    /**
     * The function `handle_interrupt_fromisr` reads digital inputs and notifies a thread to wake up when
     * the interrupt service routine is complete.
     */
    void IRAM_ATTR handle_interrupt_fromisr() {
        bool preamble = digitalRead(RADIO_PREAMBLE_DETECTED);
        bool payload = digitalRead(RADIO_PACKET_AVAIL);
        // haven-io (security note F3): only DIO0 (PacketSent while sending) ends a send. Before,
        // any edge (DIO2 preamble too) set it, and a repeat could start too early.
        if (payload) iohcRadio::txComplete = true;


        if (payload) {
            // When in TX state DIO0 is mapped to PacketSent, otherwise it
            // signals PayloadReady. Use the current radio state to disambiguate
            // without touching SPI from the ISR.
                iohcRadio::setRadioState(iohcRadio::RadioState::PAYLOAD);
        } else if (preamble) {
            iohcRadio::setRadioState(iohcRadio::RadioState::PREAMBLE);
        } else {
            iohcRadio::setRadioState(iohcRadio::RadioState::RX);
        }

        // Notify de RX state machine
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        vTaskNotifyGiveFromISR(handle_interrupt, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }

    void callbackTaskLoop(void *parameters) {
        Callback *callback = NULL;
        while (true) {
            if (xQueueReceive(callbackQueue, &callback, portMAX_DELAY) == pdPASS && callback != NULL) {
                (*callback->callback)(callback->packet);
                delete callback->packet;
                vPortFree(callback);
            }
        }
    }

    iohcRadio::iohcRadio() {
        Radio::initHardware();

        Radio::initRegisters(MAX_FRAME_LEN);
        Radio::setCarrier(Radio::Carrier::Deviation, 19200);
        Radio::setCarrier(Radio::Carrier::Bitrate, 38400);
        Radio::setCarrier(Radio::Carrier::Bandwidth, 250);
        Radio::setCarrier(Radio::Carrier::Modulation, Radio::Modulation::FSK);

        // Radio interrupts: DIO0 (packet received / sent) and DIO2.
#if defined(RADIO_SX127X)
        // haven-io: inputs declared first. Arduino 3 checks it in digitalRead() and, if not,
        // printed a warning from the interrupt handler on every radio edge.
        pinMode(RADIO_DIO0_PIN, INPUT);
        pinMode(RADIO_DIO2_PIN, INPUT);
        attachInterrupt(RADIO_DIO0_PIN, handle_interrupt_fromisr, RISING);
        attachInterrupt(RADIO_DIO2_PIN, handle_interrupt_fromisr, RISING);
#endif

        callbackQueue = xQueueCreate(20, sizeof(struct Callback *));
        auto callbackTaskCode = xTaskCreatePinnedToCore(callbackTaskLoop, "CallbackTask", 8192 /* haven-io: 4096 too small (commit 3ae26ca) */, NULL, 5, &callbackTask, 0);
        if (callbackTaskCode != pdPASS || callbackQueue == NULL) {
            logError("Radio: cannot create the callback task or its queue (%d)", callbackTaskCode);
            return;
        }

        // start state machine
        logInfo("Starting interrupt handler...");
        // haven-io: 4096 bytes (was 8192): the task uses ~0.6 KB (measured on the LilyGo T3).
        BaseType_t task_code = xTaskCreatePinnedToCore(handle_interrupt_task, "handle_interrupt_task", 4096,
                                                       this /*nullptr*//*device*/, /*tskIDLE_PRIORITY*/4,
                                                       &handle_interrupt, /*tskNO_AFFINITY*/xPortGetCoreID());
        if (task_code != pdPASS) {
            logError("Radio: cannot create the state machine task (%d)", task_code);
            return;
        }
    }

    /**
     * @brief The function `iohcRadio::getInstance()` returns a pointer to a single instance of the `iohcRadio`
     * class, creating it if it doesn't already exist.
     *
     * @return An instance of the `iohcRadio` class is being returned.
     */
    // haven-io (audit, architecture): created once, on the first call, even when two tasks ask at
    // the same time (C++ local static). Before: "if (!p) p = new ..." could create two of them.
    iohcRadio *iohcRadio::getInstance() {
        static iohcRadio *const instance = new iohcRadio();
        return instance;
    }

// Starts the radio in receive mode on scan_freqs[0]. scanTimeUs = 0 uses the default
// scan interval. rxCallback gets every frame received, txCallback every frame sent.
    void iohcRadio::start(uint8_t num_freqs, uint32_t *scan_freqs, uint32_t scanTimeUs,
                          IohcPacketDelegate rxCallback = nullptr, IohcPacketDelegate txCallback = nullptr) {
        this->num_freqs = num_freqs;
        this->scan_freqs = scan_freqs;
        this->scanTimeUs = scanTimeUs ? scanTimeUs : DEFAULT_SCAN_INTERVAL_US;
        this->rxCB = std::move(rxCallback);
        this->txCB = std::move(txCallback);

        Radio::clearBuffer();
        Radio::clearFlags();
        /* We always start at freq[0] the 1W/2W channel*/
        Radio::setCarrier(Radio::Carrier::Frequency, scan_freqs[0]); //868950000);
        Radio::setRx();
    }

// Reads the radio interrupt flags and runs the receive or send state machine.
    void iohcRadio::tickerCounter(iohcRadio *radio) {
        // Not need to put in IRAM as we reuse task for µs instead ISR
#if defined(RADIO_SX127X)
        // haven-io (security note F3): same lock as the send. A send that starts while a frame is
        // read waits for the end of the read, and the FIFO being filled is never read here.
        TxGuard guard(radio->txMutex);
        if (radioState == iohcRadio::RadioState::TX) return;
        Radio::readBytes(REG_IRQFLAGS1, _flags, sizeof(_flags));

        // If Int of PayLoad
        if (radioState == iohcRadio::RadioState::PAYLOAD) {
            // if TX ready?
            if (_flags[0] & RF_IRQFLAGS1_TXREADY) {
                Radio::clearFlags();
                if (radioState != iohcRadio::RadioState::TX) {
                    Radio::setRx();
                    radio->setRadioState(iohcRadio::RadioState::RX);
                }
                return;
            }
            // if in RX mode?
            radio->receive();
            Radio::clearFlags();
            radio->tickCounter = 0;
            radio->preCounter = 0;
            return;
        }

        if (radioState == iohcRadio::RadioState::PREAMBLE) {
            radio->tickCounter = 0;
            radio->preCounter = radio->preCounter + 1;

            // In case of Sync received resets the preamble duration
            if ((radio->preCounter * SM_GRANULARITY_US) >= SM_PREAMBLE_RECOVERY_TIMEOUT_US) {
                // Avoid hanging on a too long preamble detect
                Radio::clearFlags();
                radio->preCounter = 0;
            }
        }

        if (radioState != iohcRadio::RadioState::RX) return;

        radio->tickCounter = radio->tickCounter + 1;
        if (radio->tickCounter * SM_GRANULARITY_US < radio->scanTimeUs) return;

        radio->tickCounter = 0;

        if (radio->num_freqs == 1) return;

        radio->currentFreqIdx += 1;
        if (radio->currentFreqIdx >= radio->num_freqs)
            radio->currentFreqIdx = 0;

        Radio::setCarrier(Radio::Carrier::Frequency, radio->scan_freqs[radio->currentFreqIdx]);

#endif
    }


void iohcRadio::queueSend(std::vector<iohcPacket *> &iohcTx) {
    if (iohcTx.empty()) {
        return;
    }
    // haven-io: queue protected by a lock (from djbenbe/miopen.io, commit 31577c2)
    size_t queueDepth;
    bool refused = false;
    {
        TxGuard guard(txMutex);
        refused = sendQueue.size() >= MAX_SEND_QUEUE;
        if (!refused) sendQueue.push(std::move(iohcTx));
        queueDepth = sendQueue.size();
    }
    if (refused) {
        for (auto *packet : iohcTx) delete packet;
        iohcTx.clear();
        logWarning("Radio: send refused, %u orders already waiting", static_cast<unsigned>(queueDepth));
        return;
    }
    ets_printf("TX: Queued send batch. Queue depth=%d\n", static_cast<int>(queueDepth));
}

void iohcRadio::startQueuedSend() {
    // haven-io (audit E4): the whole start runs under the lock, radio writes included:
    // two simultaneous calls (web, MQTT, console, onTxTicker) must not take the same
    // batch, start two sends, or mix their writes to the radio.
    TxGuard guard(txMutex);
    if (radioState == RadioState::TX || packets2send.size() > 0 || sendQueue.empty()) {
        return;
    }

    packets2send = std::move(sendQueue.front());
    sendQueue.pop();
    txCounter = 0;
    auto packet = packets2send[txCounter];

    // haven-io (security note F3): TX state first (the receive side then leaves the radio alone),
    // radio in standby (no more receive interrupt), then "not sent yet". Before, a frame received
    // in between could mark the send as done and cut the long wake-up preamble.
    setRadioState(RadioState::TX);
    Radio::setStandby();
    Radio::clearFlags();
    txComplete = false;

    // 🟢 Long preamble for the first packet, sent at once
    Radio::setPreambleLength(LONG_PREAMBLE_BYTES);
    Radio::writeBytes(REG_FIFO, packet->payload.buffer, packet->buffer_length);
    Radio::setTx();
    txStartedAtUs = esp_timer_get_time();
    recordTxAirtime(frameAirtimeUs(LONG_PREAMBLE_BYTES, packet->buffer_length));  // haven-io: duty cycle

    ets_printf("TX: Sent first of %u packet(s), LONG preamble (%u bytes), %d repeats, at %llu us\n",
               static_cast<unsigned>(packets2send.size()), static_cast<unsigned>(LONG_PREAMBLE_BYTES),
               packet->repeat, esp_timer_get_time());

    // Start ticker for repeats (short preamble)
    Sender.attach_ms(packet->repeatTime, &iohcRadio::onTxTicker, (void*)this);
}

void iohcRadio::send(iohcPacket *packet) {
    std::vector<iohcPacket *> packets = { packet };
    send(packets);
}

void iohcRadio::send(std::vector<iohcPacket *> &iohcTx) {
    queueSend(iohcTx);
    startQueuedSend();
}



void iohcRadio::onTxTicker(void *arg) {
    iohcRadio *radio = (iohcRadio *)arg;
    // haven-io (audit E4): same lock as startQueuedSend(): the send state (packets2send,
    // txCounter) and the radio are never changed by two tasks at once.
    TxGuard guard(radio->txMutex);
    if (radio->txCounter >= radio->packets2send.size()) {
        return;  // late tick after the end of the send: nothing left to do
    }
    auto packet = radio->packets2send[radio->txCounter];

    // 🩵 Fallback: Check IRQFLAGS2 (0x3F) for PacketSent in FSK mode
    uint8_t irqFlags2 = Radio::readByte(0x3F); // REG_IRQFLAGS2
    if (irqFlags2 & 0x08) { // Bit 3 == PacketSent (TXDONE in FSK)
        ets_printf("FSK: Detected PacketSent (TXDONE) via register (ISR missed?)\n");
        Radio::writeByte(0x3F, 0x08); // Clear PacketSent bit
        iohcRadio::txComplete = true;
    }
    // haven-io: if the "send done" signal is lost, do not stay stuck in transmit
    // forever: after 2 s, consider the send done (from djbenbe, commit 309cf59).
    if (!radio->txComplete &&
        esp_timer_get_time() - radio->txStartedAtUs > 2000000ULL) {
        ets_printf("TX: PacketSent timeout; forcing completion\n");
        iohcRadio::txComplete = true;
    }

    // ⏳ Wait for TXDONE
    if (!radio->txComplete) {
        ets_printf("TX: Waiting for TXDONE... (state=%s)\n", radioStateToString(radio->radioState));
        return;
    }

    // ✅ TXDONE received

    // 🔁 Repeat logic
    if (packet->repeat > 0) {
        packet->repeat--;
        ets_printf("TX: Repeating current packet (%d repeats left)\n", packet->repeat);
    } else {
        // inform callback we finished sending this packet, this transfers ownership of the packet to the callback queue
        radio->sent(packet);

        radio->txCounter = radio->txCounter + 1;  // C++20: no ++ on a volatile


        // 🛑 Check if all packets are sent
        if (radio->txCounter == radio->packets2send.size()) {
            ets_printf("TX: All packets sent. Stopping Ticker.\n");
            radio->Sender.detach();
            radio->packets2send.clear();
            Radio::setRx();
            radio->setRadioState(RadioState::RX);
            radio->startQueuedSend();
            return;
        }

        packet = radio->packets2send[radio->txCounter];
        ets_printf("TX: Moving to next packet %d/%d (repeat=%d)\n",
                    radio->txCounter + 1,
                    radio->packets2send.size(),
                    packet->repeat);
    }

    // Same order as startQueuedSend(): TX state, standby, then "not sent yet".
    radio->setRadioState(RadioState::TX); // Stay TX until done
    Radio::setStandby();
    Radio::clearFlags();
    radio->txComplete = false;

    // 📡 Send next packet (short preamble)
    Radio::setPreambleLength(SHORT_PREAMBLE_BYTES);
    Radio::writeBytes(REG_FIFO, packet->payload.buffer, packet->buffer_length);
    Radio::setTx();
    radio->txStartedAtUs = esp_timer_get_time();
    recordTxAirtime(frameAirtimeUs(SHORT_PREAMBLE_BYTES, packet->buffer_length));  // haven-io: duty cycle

    ets_printf("TX: Sent packet %d/%d at %llu us\n",
               radio->txCounter + 1,
               radio->packets2send.size(),
               esp_timer_get_time());
}

bool queueCallback(IohcPacketDelegate* callback, iohcPacket* packet) {
    Callback *callbackData = (Callback*) pvPortMalloc(sizeof(Callback));
    if (callbackData == NULL) {
        return false;
    }

    callbackData->callback = callback;
    callbackData->packet = packet;

    if (xQueueSendToBack(callbackQueue, &callbackData, 0) != pdPASS) {
        vPortFree(callbackData);
        return false;
    }
    return true;
}

// A frame has been sent: logs it and hands it to txCallback, which frees it
// (freed here when there is no callback). Always returns false.
    bool iohcRadio::sent(iohcPacket *packet) {
        bool ret = false;
        if (packet) {
            packetStamp = esp_timer_get_time();
            logInfo("%s", packet->decode(true).c_str());
        }
        // haven-io: the packet is freed here when there is no callback (before: memory leak).
        // Otherwise, the callback task frees it after use (callbackTaskLoop).
        if (!txCB || !queueCallback(&txCB, packet)) {
            delete packet;
        }
        return ret;
    }

// Reads a frame from the radio FIFO and hands it to rxCallback.
    bool iohcRadio::receive() {
        toggleRxLed();
        auto iohc = new iohcPacket;
        iohc->buffer_length = 0;
        iohc->frequency = scan_freqs[currentFreqIdx];
        // haven-io: signal level of the frame. RegRssiValue = -2 x dBm (SX1276 FSK), averaged over
        // the last 0.5 ms: read right at PayloadReady, it still covers the end of the frame (at the
        // preamble interrupt it is not settled yet after the frequency change).
        iohc->rssi = -static_cast<int16_t>(Radio::readByte(REG_RSSIVALUE) / 2);

        packetStamp = esp_timer_get_time();
#if defined(RADIO_SX127X)

        // haven-io (audit C4): never write past the 32-byte frame buffer. A longer
        // frame is not io-homecontrol: the rest of the FIFO (64 bytes at most) is
        // emptied and the frame dropped.
        bool tooLong = false;
        for (uint8_t read = 0; read < RADIO_FIFO_SIZE && Radio::dataAvail(); ++read) {
            const uint8_t byte = Radio::readByte(REG_FIFO);
            if (iohc->buffer_length < sizeof(iohc->payload.buffer)) {
                iohc->payload.buffer[iohc->buffer_length++] = byte;
            } else {
                tooLong = true;
            }
        }
        if (tooLong) {
            delete iohc;
            digitalWrite(RX_LED, false);
            return true;
        }

#endif

        // A spurious wakeup (RF noise triggering the preamble detector with
        // no real payload following) leaves buffer_length below a valid header size. Drop it
        // here instead of logging/dispatching a phantom all-zero packet.
        if (iohc->buffer_length < sizeof(_header)) {
            delete iohc;
            digitalWrite(RX_LED, false);
            return true;
        }

        logInfo("%s", iohc->decode(true).c_str());

        if (!rxCB || !queueCallback(&rxCB, iohc)) {
            delete iohc;
        }
        digitalWrite(RX_LED, false);
        return true;
    }

    const char* iohcRadio::radioStateToString(RadioState state) {
    switch (state) {
        case RadioState::IDLE:     return "IDLE";
        case RadioState::RX:       return "RX";
        case RadioState::TX:       return "TX";
        case RadioState::PREAMBLE: return "PREAMBLE";
        case RadioState::PAYLOAD:  return "PAYLOAD";
        default:                   return "UNKNOWN";
    }
    }


    void IRAM_ATTR iohcRadio::setRadioState(RadioState newState) {
        radioState = newState;
    }
}
