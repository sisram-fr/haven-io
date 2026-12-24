// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : fuite de mémoire corrigée dans sent(), vieux code en commentaire retiré.
// Modifié par sqidram (2026) pour Haven-io : verrou sur la file d'envoi radio,
// délai de sécurité en émission, mémoire de la tâche de rappel.
// Modifié par sqidram (2026) pour Haven-io : code jamais compilé ou jamais appelé retiré (radio CC1101, ESP8266, i_preamble, i_payload,
//   mesures RSSI/SNR/AFC jamais lues, ancienne fonction send en commentaire, send_lock).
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
#define LONG_PREAMBLE_MS 1920
#define SHORT_PREAMBLE_MS 40

namespace IOHC {
    iohcRadio *iohcRadio::_iohcRadio = nullptr;
    volatile unsigned long iohcRadio::_g_payload_millis = 0L;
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


    /**
     * The function `handle_interrupt_task` waits for a notification and then calls the `tickerCounter`
     * function if certain conditions are met.
     *
     * @param pvParameters The `pvParameters` parameter in the `handle_interrupt_task` function is a void
     * pointer that can be used to pass any data or object to the task when it is created. In this specific
     * function, it is being cast to a pointer of type `iohcRadio` and then passed to the
     */
    void IRAM_ATTR handle_interrupt_task(void *pvParameters) {
        static uint32_t thread_notification;
        const TickType_t xMaxBlockTime = pdMS_TO_TICKS(655 * 4); // 218.4 );
        while (true) {
            thread_notification = ulTaskNotifyTake(pdTRUE, xMaxBlockTime/*xNoDelay*/); // Attendre la notification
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
        iohcRadio::txComplete = true;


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

        // Interruptions de la radio : DIO0 (paquet reçu / envoyé) et DIO2.
#if defined(RADIO_SX127X)
        attachInterrupt(RADIO_DIO0_PIN, handle_interrupt_fromisr, RISING);
        attachInterrupt(RADIO_DIO2_PIN, handle_interrupt_fromisr, RISING);
#endif

        callbackQueue = xQueueCreate(20, sizeof(struct Callback *));
        auto callbackTaskCode = xTaskCreatePinnedToCore(callbackTaskLoop, "CallbackTask", 8192 /* haven-io : 4096 trop juste (commit 3ae26ca) */, NULL, 5, &callbackTask, 0);
        if (callbackTaskCode != pdPASS || callbackQueue == NULL) {
            printf("ERROR: Can't create callback-task or corresponding queue %d\n", callbackTaskCode);
            return;
        }

        // start state machine
        printf("Starting Interrupt Handler...\n");
        BaseType_t task_code = xTaskCreatePinnedToCore(handle_interrupt_task, "handle_interrupt_task", 8192,
                                                       this /*nullptr*//*device*/, /*tskIDLE_PRIORITY*/4,
                                                       &handle_interrupt, /*tskNO_AFFINITY*/xPortGetCoreID());
        if (task_code != pdPASS) {
            printf("ERROR STATEMACHINE Can't create task %d\n", task_code);
            return;
        }
    }

    /**
     * @brief The function `iohcRadio::getInstance()` returns a pointer to a single instance of the `iohcRadio`
     * class, creating it if it doesn't already exist.
     *
     * @return An instance of the `iohcRadio` class is being returned.
     */
    iohcRadio *iohcRadio::getInstance() {
        if (!_iohcRadio)
            _iohcRadio = new iohcRadio();
        return _iohcRadio;
    }

/**
 * The `start` function initializes the radio with specified parameters and sets it to receive mode.
 *
 * @param num_freqs The `num_freqs` parameter in the `start` function represents the number of
 * frequencies to scan. It is of type `uint8_t`, which means it is an unsigned 8-bit integer. This
 * parameter specifies how many frequencies the radio will scan during operation.
 * @param scan_freqs The `scan_freqs` parameter is an array of `uint32_t` values that represent the
 * frequencies to be scanned during the radio operation. The `start` function initializes the radio
 * with the provided frequencies for scanning.
 * @param scanTimeUs The `scanTimeUs` parameter in the `start` function of the `iohcRadio` class
 * represents the time interval in microseconds for scanning frequencies. If a specific value is
 * provided for `scanTimeUs`, it will be used as the scan interval. Otherwise, the default scan
 * interval defined as
 * @param rxCallback The `rxCallback` parameter is of type `IohcPacketDelegate`, which is a delegate or
 * function pointer that will be called when a packet is received by the radio. It is set to `nullptr`
 * by default if not provided during the function call.
 * @param txCallback The `txCallback` parameter in the `start` function of the `iohcRadio` class is of
 * type `IohcPacketDelegate`. It is a callback function that will be called when a packet is
 * transmitted by the radio. This callback function can be provided by the user of the `
 */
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

/**
 * The `tickerCounter` function in C++ handles various radio operations based on different conditions
 * and configurations for the SX127X radio.
 *
 * @param radio The `radio` parameter in the `iohcRadio::tickerCounter` function is a pointer to an
 * instance of the `iohcRadio` class. This pointer is used to access and modify the properties and
 * methods of the `iohcRadio` object within the function. The function uses this pointer
 *
 * @return In the provided code snippet, the function `tickerCounter` is returning different values
 * based on the conditions met within the function. Here is a breakdown of the possible return
 * scenarios:
 */
    void IRAM_ATTR iohcRadio::tickerCounter(iohcRadio *radio) {
        // Not need to put in IRAM as we reuse task for µs instead ISR
#if defined(RADIO_SX127X)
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
                // radio->sent(radio->packets2send[radio->txCounter]); // Put after Workaround to permit MQTT sending. No more needed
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
    // haven-io : file protégée par un verrou (repris de djbenbe/miopen.io, commit 31577c2)
    xSemaphoreTake(sendQueueMutex, portMAX_DELAY);
    sendQueue.push(std::move(iohcTx));
    const auto queueDepth = sendQueue.size();
    xSemaphoreGive(sendQueueMutex);
    ets_printf("TX: Queued send batch. Queue depth=%d\n", static_cast<int>(queueDepth));
}

void iohcRadio::startQueuedSend() {
    // Prendre le lot suivant sous verrou : deux appels simultanés ne doivent pas
    // prendre le même lot ni démarrer deux envois en même temps.
    xSemaphoreTake(sendQueueMutex, portMAX_DELAY);
    if (radioState == RadioState::TX || packets2send.size() > 0 || sendQueue.empty()) {
        xSemaphoreGive(sendQueueMutex);
        return;
    }

    packets2send = std::move(sendQueue.front());
    sendQueue.pop();
    txCounter = 0;
    txComplete = false;
    setRadioState(RadioState::TX);
    xSemaphoreGive(sendQueueMutex);
    ets_printf("TX: Preparing %d packet(s)\n", packets2send.size());

    auto packet = packets2send[txCounter];

    // 🟢 Set long preamble for first packet
    Radio::setPreambleLength(LONG_PREAMBLE_MS);
    ets_printf("TX: Using LONG preamble (%d ms)\n", LONG_PREAMBLE_MS);

    // Send first packet immediately
    Radio::setStandby();
    Radio::clearFlags();
    Radio::writeBytes(REG_FIFO, packet->payload.buffer, packet->buffer_length);
    Radio::setTx();
    txStartedAtUs = esp_timer_get_time();

    ets_printf("TX: Sent first packet (%d repeats) at %llu us\n", packet->repeat, esp_timer_get_time());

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
    auto packet = radio->packets2send[radio->txCounter];

    // 🩵 Fallback: Check IRQFLAGS2 (0x3F) for PacketSent in FSK mode
    uint8_t irqFlags2 = Radio::readByte(0x3F); // REG_IRQFLAGS2
    if (irqFlags2 & 0x08) { // Bit 3 == PacketSent (TXDONE in FSK)
        ets_printf("FSK: Detected PacketSent (TXDONE) via register (ISR missed?)\n");
        Radio::writeByte(0x3F, 0x08); // Clear PacketSent bit
        iohcRadio::txComplete = true;
    }
    // haven-io : si le signal « envoi terminé » se perd, ne pas rester bloqué en émission
    // pour toujours : au bout de 2 s, considérer l'envoi comme fait (repris de djbenbe, commit 309cf59).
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
    ESP_LOGD("RADIO", "TXDONE flag set, ready to send repeat or next packet.\n");

    // 🔁 Repeat logic
    if (packet->repeat > 0) {
        packet->repeat--;
        ets_printf("TX: Repeating current packet (%d repeats left)\n", packet->repeat);
    } else {
        // inform callback we finished sending this packet, this transfers ownership of the packet to the callback queue
        radio->sent(packet);

        radio->txCounter++;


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

    radio->txComplete = false;

    radio->setRadioState(RadioState::TX); // Stay TX until done

    // 📡 Send next packet (short preamble)
    Radio::setPreambleLength(SHORT_PREAMBLE_MS);
    Radio::setStandby();
    Radio::clearFlags();
    Radio::writeBytes(REG_FIFO, packet->payload.buffer, packet->buffer_length);
    Radio::setTx();
    radio->txStartedAtUs = esp_timer_get_time();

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

/**
 * The `sent` function in the `iohcRadio` class checks if a callback function `txCB` is set and calls
 * it with a packet as a parameter, returning the result.
 *
 * @param packet The `packet` parameter is a pointer to an object of type `iohcPacket`.
 *
 * @return The `sent` function is returning a boolean value, which is determined by the result of
 * calling the `txCB` function with the `packet` parameter. If `txCB` is not null, the return value
 * will be the result of calling `txCB(packet)`, otherwise it will be `false`.
 */
    bool IRAM_ATTR iohcRadio::sent(iohcPacket *packet) {
        bool ret = false;
        if (packet) {
            packetStamp = esp_timer_get_time();
            packet->decode(true);
            addLogMessage(String(packet->decodeToString(true).c_str()));
        }
        // haven-io : le paquet est libéré ici s'il n'y a pas de fonction de rappel (avant : fuite de mémoire).
        // Sinon, la tâche de rappel le libère après usage (callbackTaskLoop).
        if (!txCB || !queueCallback(&txCB, packet)) {
            delete packet;
        }
        return ret;
    }

/**
 * The `iohcRadio::receive` function in C++ toggles an LED, reads radio data, processes it, and
 * triggers a callback function.
 *
 * @param stats The `stats` parameter in the `iohcRadio::receive` function is a boolean parameter that
 * is used to determine whether to gather additional statistics during the radio reception process. If
 * `stats` is set to `true`, the function will collect and process additional information such as RSSI
 * (Received Signal
 *
 * @return The function `iohcRadio::receive` is returning a boolean value `true`.
 */
    bool IRAM_ATTR iohcRadio::receive() {
        digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
        auto iohc = new iohcPacket;
        iohc->buffer_length = 0;
        iohc->frequency = scan_freqs[currentFreqIdx];

        _g_payload_millis = esp_timer_get_time();
        packetStamp = _g_payload_millis;
#if defined(RADIO_SX127X)

        while (Radio::dataAvail()) {
            iohc->payload.buffer[iohc->buffer_length++] = Radio::readByte(REG_FIFO);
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

        iohc->decode(true);
        addLogMessage(String(iohc->decodeToString(true).c_str()));

        if (rxCB && !queueCallback(&rxCB, iohc)) {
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
        // Optional debug:
        ets_printf("State: %s\n", radioStateToString(newState));
    }
}
