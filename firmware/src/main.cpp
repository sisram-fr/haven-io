// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : réception des trames découpée en petites fonctions (msgRcvd), vieux code en commentaire retiré.
// Modifié par sqidram (2026) pour Haven-io : fuseau horaire et raison du démarrage dans le journal.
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

#include "esp_log.h"
#include "board_config.h"
#include "core/firmware_version.h"
#include "user_config.h"

#include "protocol/crypto_2w_utils.h"
#include "protocol/iohc_crypto.h"
#include "radio/iohc_radio.h"

#include "devices/system_table.h"
#include "core/file_system.h"
#include <ArduinoJson.h>
#include "devices/remote_1w.h"
#include "devices/cozy_2w.h"
#include "devices/other_2w.h"
#include "devices/remote_map.h"
#include "core/console.h"
#include "network/version_info.h"
#if defined(MQTT)
#include "network/mqtt.h"
#endif
#include "network/wifi_connection.h"
#include "core/nvs.h"
#include "core/log_buffer.h"
#include <stdarg.h>
#include <algorithm>
#include <cstring>

#if defined(WEBSERVER)
#include "network/web_server.h"
#endif
#include "LittleFS.h"
//#include <WiFi.h> // Assuming WiFi is used and initialized elsewhere or will be here.


#include "user_config.h"
#include "display/oled.h"


extern "C" {
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
}

void txUserBuffer(Tokens *cmd);
void testKey();
void scanDump();
bool publishMsg(IOHC::iohcPacket *iohc);
bool msgRcvd(IOHC::iohcPacket *iohc);

// haven-io : trame envoyée -> événement « TX » sur MQTT, puis traitement habituel
static bool publishTxMsg(IOHC::iohcPacket *iohc) {
#if defined(MQTT)
    publishRadioLogEvent(iohc, "TX");
#endif
    return publishMsg(iohc);
}
bool msgArchive(IOHC::iohcPacket *iohc);



uint8_t keyCap[16] = {};

IOHC::iohcRadio *radioInstance;
IOHC::iohcPacket *radioPackets[IOHC_INBOUND_MAX_PACKETS];

uint8_t nextPacket = 0;

IOHC::iohcSystemTable *sysTable;
IOHC::iohcRemote1W *remote1W;
IOHC::iohcCozyDevice2W *cozyDevice2W;
IOHC::iohcOtherDevice2W *otherDevice2W;
IOHC::iohcRemoteMap *remoteMap;

uint32_t frequencies[] = FREQS2SCAN;
constexpr uint8_t kNumScanFrequencies =
    static_cast<uint8_t>(sizeof(frequencies) / sizeof(frequencies[0]));

using namespace IOHC;

// Custom log vprintf that also stores to buffer
int log_to_buffer_and_serial(const char *format, va_list args) {
    char buf[256];
    vsnprintf(buf, sizeof(buf), format, args); // Format naar buffer
    addLogMessage(String(buf));                // In je logbuffer
    return Serial.printf("%s", buf);           // Ook naar Serial
}

// haven-io : raison du dernier démarrage, notée dans le journal (repris de djbenbe, commit 705b405)
static const char *resetReasonName(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON:   return "power on";
        case ESP_RST_EXT:       return "external reset";
        case ESP_RST_SW:        return "software restart";
        case ESP_RST_PANIC:     return "crash (panic)";
        case ESP_RST_INT_WDT:   return "interrupt watchdog";
        case ESP_RST_TASK_WDT:  return "task watchdog";
        case ESP_RST_WDT:       return "other watchdog";
        case ESP_RST_DEEPSLEEP: return "deep sleep wake";
        case ESP_RST_BROWNOUT:  return "brownout (power too low)";
        case ESP_RST_SDIO:      return "SDIO";
        default:                return "unknown";
    }
}

void setup() {

    Serial.begin(115200);       //Start serial connection for debug and manual input
    setenv("TZ", TIME_ZONE, 1);  // haven-io : fuseau horaire avant toute synchronisation
    tzset();
    esp_log_set_vprintf(log_to_buffer_and_serial);
    {
        const esp_reset_reason_t resetReason = esp_reset_reason();
        addLogMessage(String("Boot reset reason: ") + resetReasonName(resetReason) +
                      " (code=" + String(static_cast<int>(resetReason)) + ")");
    }
    esp_log_level_set("*", ESP_LOG_WARN);     // haven-io : était DEBUG ; mettre ESP_LOG_DEBUG pour diagnostiquer

    Serial.printf("Firmware version: %s\n", firmwareVersion());


    initDisplay(); // Init OLED display

    pinMode(RX_LED, OUTPUT); // Blink this LED
    digitalWrite(RX_LED, 1);

    // Mount LittleFS filesystem
#if defined(ESP32)
    // LittleFS.begin(); // Original call, replaced by new init below
    if(!LittleFS.begin()){
        Serial.println("An Error has occurred while mounting LittleFS");
        // Handle error appropriately, maybe by halting or indicating failure
        return;
    }
    Serial.println("LittleFS mounted successfully");
#endif
    nvs_init();

    // Load 1W device definitions before starting network services so
    // that /api/devices can immediately return the configured remotes.
    remote1W = IOHC::iohcRemote1W::getInstance();

    radioInstance = IOHC::iohcRadio::getInstance();
    radioInstance->start(kNumScanFrequencies, frequencies, 0, msgRcvd,
                         publishTxMsg); //msgArchive); //, msgRcvd);

    sysTable = IOHC::iohcSystemTable::getInstance();

    cozyDevice2W = IOHC::iohcCozyDevice2W::getInstance();
    otherDevice2W = IOHC::iohcOtherDevice2W::getInstance();
    remoteMap = IOHC::iohcRemoteMap::getInstance();

    //   AES_init_ctx(&ctx, transfert_key); // PreInit AES for cozy (1W use original version) TODO

    Cmd::createCommands();

    // Initialize network services after devices are ready
    initWifi();
    initVersionInfo();
#if defined(MQTT)
    initMqtt();
#endif
    Cmd::kbd_tick.attach_ms(500, Cmd::cmdFuncHandler);


    printf("Startup completed. type help to see what you can do!\n");
    digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
}

/**
 * The function `forgePacket` modifies a given `iohcPacket` structure with specific values and
 * settings.
 * 
 * @param packet The `packet` parameter is a pointer to an `iohcPacket` struct.
 * @param toSend The `vector` parameter in the `forgePacket` function is a `std::vector<uint8_t>` type,
 * which is a standard C++ container that stores a sequence of elements of type `uint8_t` (unsigned
 * 8-bit integer). In this function, the size of the `
 */
/**
* @brief Creates a iohcPacket with the given data to send. 
* @param packet * The packet you want to forge
* @param toSend The data that will be added to the packet
*/
void IRAM_ATTR forgePacket(iohcPacket* packet, const std::vector<uint8_t> &toSend) {
    digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
    IOHC::packetStamp = esp_timer_get_time();

    // Common Flags
    // 8 if protocol version is 0 else 10
    packet->payload.packet.header.CtrlByte1.asStruct.MsgLen = sizeof(_header) - 1;
    packet->payload.packet.header.CtrlByte1.asStruct.Protocol = 0;
    packet->payload.packet.header.CtrlByte1.asStruct.StartFrame = 1;
    packet->payload.packet.header.CtrlByte1.asStruct.EndFrame = 0;
    packet->payload.packet.header.CtrlByte1.asByte += toSend.size();
    memcpy(packet->payload.buffer + 9, toSend.data(), toSend.size());
    packet->buffer_length = toSend.size() + 9;

    packet->payload.packet.header.CtrlByte2.asByte = 0;

    packet->frequency = CHANNEL2;
    packet->repeatTime = 25;
    packet->repeat = 0;
    packet->lock = false;
}

// ---- haven-io : réception d'une trame radio ----
// Avant, tout était dans un seul switch de 400 lignes dans msgRcvd(). Il est découpé
// en petites fonctions par famille de commandes ; le comportement est inchangé.

// Note l'adresse de l'émetteur et écrit « Command received from … » dans le journal.
static void logIncomingFrame(IOHC::iohcPacket *iohc) {
    IOHC::Address3 lastFrom{};
    memcpy(lastFrom.b, iohc->payload.packet.header.source, sizeof(lastFrom.b));
    IOHC::lastFromAddress.store(lastFrom);
#if defined(WEBSERVER)
    broadcastLastAddress(bytesToHexString(lastFrom.b, sizeof(lastFrom.b)).c_str());
#endif
    String deviceId =
        bytesToHexString(iohc->payload.packet.header.source,
                         sizeof(iohc->payload.packet.header.source))
            .c_str();
    String deviceName = "Unknown device";
    const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
    auto rit = std::find_if(
        remotes.begin(), remotes.end(), [&](const auto &r) {
          return memcmp(r.node, iohc->payload.packet.header.source,
                        sizeof(r.node)) == 0;
        });
    if (rit != remotes.end()) {
      deviceName = rit->name.c_str();
    } else if (remoteMap) {
      const auto *entry = remoteMap->find(iohc->payload.packet.header.source);
      if (entry)
        deviceName = entry->name.c_str();
    }
    addLogMessage("Command received from " + deviceId +
                  " (" + deviceName + ")");
}

// 2W : appairage d'un appareil (découverte, transfert de clé)
static void handle2WPairing(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case iohcDevice::RECEIVED_DISCOVER_0x28: {
            printf("2W Pairing Asked\n");
            if (!Cmd::pairMode) break;

            // 0x0b OverKiz 0x0c Atlantic
            std::vector<uint8_t> toSend = {0xff, 0xc0, 0xba, 0x11, 0xad, 0x0b, 0xcc, 0x00, 0x00};

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_DISCOVER_ANSWER_0x29;
 
            /* Swap */
            memcpy(packet->payload.packet.header.source, cozyDevice2W->gateway, 3);
            memcpy(packet->payload.packet.header.target, iohc->payload.packet.header.source, 3);

            packet->delayed = 250;
            packet->repeat = 0;

            digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
            radioInstance->send(packet);
            break;
        }
        case iohcDevice::RECEIVED_DISCOVER_ANSWER_0x29: {
            printf("2W Device want to be paired\n");
            if (!Cmd::pairMode) break;

            std::vector<uint8_t> deviceAsked;
            deviceAsked.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 18);
            for (unsigned char i: deviceAsked) {
                printf("%02X ", i);
            }
            printf("\n");

            printf("Sending SEND_DISCOVER_ACTUATOR_0x2C \n");

            // std::vector<uint8_t> toSend = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}; // 38
            std::vector<uint8_t> toSend = {}; // SEND_DISCOVER_ACTUATOR_0x2C

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = iohcDevice::SEND_DISCOVER_ACTUATOR_0x2C;

            /* Swap */
            memcpy(packet->payload.packet.header.source, iohc->payload.packet.header.target, 3);
            memcpy(packet->payload.packet.header.target, iohc->payload.packet.header.source, 3);

            packet->repeat = 1;

            radioInstance->send(packet);
            digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
            break;
        }
        case iohcDevice::RECEIVED_DISCOVER_REMOTE_ANSWER_0x2B: {
            sysTable->addObject(iohc->payload.packet.header.source, iohc->payload.packet.msg.p0x2b.backbone,
                                iohc->payload.packet.msg.p0x2b.actuator, iohc->payload.packet.msg.p0x2b.manufacturer,
                                iohc->payload.packet.msg.p0x2b.info);
            break;
        }
        case iohcDevice::RECEIVED_DISCOVER_ACTUATOR_0x2C: {
            printf("2W Actuator Ack Asked\n");
            if (!Cmd::pairMode) break;

            std::vector<uint8_t> toSend = {};

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_DISCOVER_ACTUATOR_ACK_0x2D;

            /* Swap */
            memcpy(packet->payload.packet.header.source, iohc->payload.packet.header.target, 3);
            memcpy(packet->payload.packet.header.target, iohc->payload.packet.header.source, 3);

            packet->delayed = 250;
            packet->repeat = 0;

            radioInstance->send(packet);
            digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
            break;
        }
        case iohcDevice::RECEIVED_LAUNCH_KEY_TRANSFERT_0x38: {
            printf("2W Key Transfert Asked after Command %2.2X\n", iohc->payload.packet.header.cmd);
            if (!Cmd::pairMode) break;

            std::vector<uint8_t> key_transfert;
            key_transfert.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 15);

            for (unsigned char i: key_transfert) {
                printf("%02X ", i);
            }
            printf("\n");
            std::vector<uint8_t> data = {IOHC::iohcDevice::SEND_ASK_CHALLENGE_0x31}; //0x38
            unsigned char initial_value[16];
            constructInitialValue(data, initial_value, data.size(), key_transfert, nullptr);
            Serial.printf("2) Initial value used for key encryption: ");
            for (unsigned char i: initial_value) {
                printf("%02X ", i);
            }
            printf("\n");

            AES_init_ctx(&ctx, transfert_key);
            uint8_t encrypted_key[16];
            AES_ECB_encrypt(&ctx, initial_value);
            //  XORing transfert_key
            for (int i = 0; i < 16; i++) {
                encrypted_key[i] = initial_value[i] ^ transfert_key[i];
            }
            printf("2) Encrypted 2-way key to be sent with SEND_KEY_TRANSFERT_0x32: ");
            for (unsigned char i: encrypted_key) {
                printf("%02X ", i);
            }
            printf("\n");
            std::vector<uint8_t> toSend;
            toSend.assign(encrypted_key, encrypted_key + 16);

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_KEY_TRANSFERT_0x32;
            cozyDevice2W->memorizeSend.memorizedCmd = IOHC::iohcDevice::SEND_KEY_TRANSFERT_0x32;

            /* Swap */
            memcpy(packet->payload.packet.header.source, iohc->payload.packet.header.target, 3);
            memcpy(packet->payload.packet.header.target, iohc->payload.packet.header.source, 3);

            packet->repeat = 0;

            radioInstance->send(packet);
            digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
            break;
        }
        default:
            break;
    }
}

// 2W : écritures privées et réponse au « challenge » d'authentification
static void handle2WChallenge(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case iohcDevice::RECEIVED_WRITE_PRIVATE_0x20:  {
            cozyDevice2W->memorizeSend.memorizedCmd = iohc->payload.packet.header.cmd;
            IOHC::lastSendCmd = iohc->payload.packet.header.cmd;
            break;
        }
        case iohcDevice::RECEIVED_PRIVATE_ACK_0x21: {
            // Answer of 0x20, publish the confirmed command
            break;
        }
        case iohcDevice::RECEIVED_CHALLENGE_REQUEST_0x3C: {
            // Answer only to our gateway, not to others devices
            if (cozyDevice2W->isFake(iohc->payload.packet.header.source, iohc->payload.packet.header.target)) {
                AES_init_ctx(&ctx, transfert_key);

                // IVdata is the challenge with commandId put on start
                std::vector<uint8_t> challengeAsked;
                challengeAsked.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 15);
                const size_t lastSendCmd = IOHC::lastSendCmd.load();
                printf("Challenge asked after LastSend Command %2.2X\n", lastSendCmd);
                printf("Challenge asked after Memorized Command %2.2X\n", cozyDevice2W->memorizeSend.memorizedCmd);

                if (Cmd::scanMode) {
                    otherDevice2W->mapValid[lastSendCmd] = iohcDevice::RECEIVED_CHALLENGE_REQUEST_0x3C;
                    break;
                }

                std::vector<uint8_t> IVdata = cozyDevice2W->memorizeSend.memorizedData;
                IVdata.insert(IVdata.begin(), cozyDevice2W->memorizeSend.memorizedCmd);

                auto* packet = new iohcPacket;

                packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_CHALLENGE_ANSWER_0x3D;

                unsigned char initial_value[16];
                constructInitialValue(IVdata, initial_value, IVdata.size(), challengeAsked, nullptr);
                AES_ECB_encrypt(&ctx, initial_value);
                uint8_t dataLen = 6;

                if (cozyDevice2W->memorizeSend.memorizedCmd == IOHC::iohcDevice::RECEIVED_ASK_CHALLENGE_0x31) {
                    packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_KEY_TRANSFERT_0x32;
                    dataLen = 16;
                    IVdata = {IOHC::iohcDevice::RECEIVED_ASK_CHALLENGE_0x31};
                    constructInitialValue(IVdata, initial_value, 1, challengeAsked, nullptr);
                    AES_ECB_encrypt(&ctx, initial_value);
                    for (int i = 0; i < dataLen; i++)
                        initial_value[i] = initial_value[i] ^ transfert_key[i];
                    cozyDevice2W->memorizeSend.memorizedCmd = IOHC::iohcDevice::SEND_KEY_TRANSFERT_0x32;
                    cozyDevice2W->memorizeSend.memorizedData.assign(initial_value, initial_value + 16);
                }

                std::vector<uint8_t> toSend;
                toSend.assign(initial_value, initial_value + dataLen);
                forgePacket(packet, toSend);

                /* Swap */
                memcpy(packet->payload.packet.header.source, iohc->payload.packet.header.target, 3);
                memcpy(packet->payload.packet.header.target, iohc->payload.packet.header.source, 3);

                packet->repeatTime = 6;
                packet->repeat = 1;

                radioInstance->send(packet);

                printf("Challenge response %2.2X: ", packet->payload.packet.header.cmd);
                for (int i = 0; i < dataLen; i++)
                    printf("%02X ", initial_value[i]);
                printf("\n");

                digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
            }
            break;
        }
        default:
            break;
    }
}

// Commandes 0x00/0x01/0x03/0x19 : télécommande 1W liée (RemoteMap) ou autre appareil 2W
static void handleActuatorCommand(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case 0X00:
        case 0x01:
        case 0x03:
        case 0x19: {
            if (iohc->payload.packet.header.CtrlByte1.asStruct.Protocol == 1 && iohc->payload.packet.header.cmd == 0x00) {
                uint16_t main = (iohc->payload.packet.msg.p0x00_14.main[0] << 8) | iohc->payload.packet.msg.p0x00_14.main[1];
                const char *action = "unknown";
                switch (main) {
                    case 0x0000: action = "OPEN"; break;
                    case 0xC800: action = "CLOSE"; break;
                    case 0xD200: action = "STOP"; break;
                    case 0xD803: action = "VENT"; break;
                    case 0x6400: action = "FORCE"; break;
                    default: break;
                }
                display1WAction(iohc->payload.packet.header.source, action, "RX");
                if (const auto *map = remoteMap ? remoteMap->find(iohc->payload.packet.header.source) : nullptr) {
                    IOHC::RemoteButton btn;
                    bool recognized = true;
                    if (!strcmp(action, "OPEN")) btn = IOHC::RemoteButton::Open;
                    else if (!strcmp(action, "CLOSE")) btn = IOHC::RemoteButton::Close;
                    else if (!strcmp(action, "STOP")) btn = IOHC::RemoteButton::Stop;
                    else if (!strcmp(action, "VENT")) btn = IOHC::RemoteButton::Vent;
                    else if (!strcmp(action, "FORCE")) btn = IOHC::RemoteButton::ForceOpen;
                    else recognized = false; // unsupported 1W command - ignore, don't dispatch as a phantom Stop

                    if (recognized) {
                        for (const auto &desc : map->devices) {
                            iohcRemote1W::getInstance()->handleRemoteAction(btn, desc);
                        }
                    }
                }
            } else {
                otherDevice2W->memorizeOther2W.memorizedCmd = iohc->payload.packet.header.cmd;
                cozyDevice2W->memorizeSend.memorizedCmd = iohc->payload.packet.header.cmd;
            }
            break;
        }
        default:
            break;
    }
}

// 2W : demande (0x50) et réponse (0x51) du nom de la passerelle
static void handleNameExchange(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case iohcDevice::RECEIVED_GET_NAME_0x50: {
            if (cozyDevice2W->isFake(iohc->payload.packet.header.source, iohc->payload.packet.header.target)) {
            // MY_GATEWAY 4d595f47415445574159
            std::vector<uint8_t> toSend = {0x4d, 0x59, 0x5f, 0x47, 0x41, 0x54, 0x45, 0x57, 0x41, 0x59};
            toSend.resize(16);
            
            auto* packet = new iohcPacket;

            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = 0x51;

            /* Swap */
            memcpy(packet->payload.packet.header.source, cozyDevice2W->gateway, 3);
            memcpy(packet->payload.packet.header.target, iohc->payload.packet.header.source, 3);

            packet->delayed = 50;
            packet->repeat = 0;

            radioInstance->send(packet);
            digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
            }
            break;
        }
        case 0x51: {
            std::vector<uint8_t> nameReceived;
            nameReceived.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 25);

            for (char byte: nameReceived) {
                printf("%c", std::toupper(byte));
            }
            printf("\n");
            break;
        }
        default:
            break;
    }
}

// 2W : réponses notées pendant le mode « scan »
static void handleScanAnswer(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case 0x04:
        case 0x0D:
        case iohcDevice::RECEIVED_DISCOVER_ACTUATOR_ACK_0x2D:
        case 0x4B:
        case 0x55:
        case 0x57:
        case 0x59: {
            if (Cmd::scanMode) {
                otherDevice2W->memorizeOther2W = {};
                otherDevice2W->mapValid[IOHC::lastSendCmd] = iohc->payload.packet.header.cmd;
            }
        break;
    }
        case iohcDevice::RECEIVED_STATUS_0xFE: {
            if (Cmd::scanMode) {
                otherDevice2W->memorizeOther2W = {};
                otherDevice2W->mapValid[IOHC::lastSendCmd] = iohc->payload.buffer[9];
            }
            break;
        }
        default:
            break;
    }
}

// 1W : apprentissage d'une télécommande (clé, mode appairage, contrôle du MAC)
static void handle1WLearning(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case 0x30: {
            for (uint8_t idx = 0; idx < 16; idx++)
                keyCap[idx] = iohc->payload.packet.msg.p0x30.enc_key[idx];

            iohcCrypto::encrypt_1W_key((const uint8_t *) iohc->payload.packet.header.source, (uint8_t *) keyCap);
            printf("CLEAR KEY: ");
            for (unsigned char idx: keyCap)
                printf("%2.2X", idx);
            printf("\n");
            break;
        }
        case 0X2E: {
            printf("1W Learning mode\n");
            break;
        }
        case 0x39: {
            if (keyCap[0] == 0) break;
            uint8_t hmac[16];
            std::vector<uint8_t> frame(&iohc->payload.packet.header.cmd, &iohc->payload.packet.header.cmd + 2);
            // frame = {0x39, 0x00}; //
            iohcCrypto::create_1W_hmac(hmac, iohc->payload.packet.msg.p0x39.sequence, keyCap, frame);
            printf("MAC: ");
            for (uint8_t idx = 0; idx < 6; idx++)
                printf("%2.2X", hmac[idx]);
            printf("\n");
            break;
        }
        default:
            break;
    }
}

bool msgRcvd(IOHC::iohcPacket *iohc) {
#if defined(MQTT)
    publishRadioLogEvent(iohc, "RX");  // haven-io : trame reçue -> événement « RX »
#endif
    logIncomingFrame(iohc);

    switch (iohc->payload.packet.header.cmd) {
        case iohcDevice::RECEIVED_DISCOVER_0x28:
        case iohcDevice::RECEIVED_DISCOVER_ANSWER_0x29:
        case iohcDevice::RECEIVED_DISCOVER_REMOTE_ANSWER_0x2B:
        case iohcDevice::RECEIVED_DISCOVER_ACTUATOR_0x2C:
        case iohcDevice::RECEIVED_LAUNCH_KEY_TRANSFERT_0x38:
            handle2WPairing(iohc);
            break;
        case iohcDevice::RECEIVED_WRITE_PRIVATE_0x20:
        case iohcDevice::RECEIVED_PRIVATE_ACK_0x21:
        case iohcDevice::RECEIVED_CHALLENGE_REQUEST_0x3C:
            handle2WChallenge(iohc);
            break;
        case 0X00:
        case 0x01:
        case 0x03:
        case 0x19:
            handleActuatorCommand(iohc);
            break;
        case iohcDevice::RECEIVED_GET_NAME_0x50:
        case 0x51:
            handleNameExchange(iohc);
            break;
        case 0x04:
        case 0x0D:
        case iohcDevice::RECEIVED_DISCOVER_ACTUATOR_ACK_0x2D:
        case 0x4B:
        case 0x55:
        case 0x57:
        case 0x59:
        case iohcDevice::RECEIVED_STATUS_0xFE:
            handleScanAnswer(iohc);
            break;
        case 0x30:
        case 0X2E:
        case 0x39:
            handle1WLearning(iohc);
            break;
        case iohcDevice::RECEIVED_CHALLENGE_ANSWER_0x3D:
        case 0x48:
        case 0x49:
        case 0x4A:
        case 0X05: break;
        default:
            printf("Received Unknown command %02X ", iohc->payload.packet.header.cmd);
            return false;
    }

    publishMsg(iohc);
    return true;
}

/**
 * The function creates a JSON message from an `iohcPacket` object and publishes it using
 * MQTT if enabled.
 * 
 * @param iohc The `iohc` parameter is a pointer to an object of type `IOHC::iohcPacket`. The function
 * `publishMsg` takes this pointer as input and processes the data within the `iohc` object to create a
 * JSON message and publish it using MQTT if the conditions are met.
 * 
 * @return The function `publishMsg` is returning `false`.
 */
bool publishMsg(IOHC::iohcPacket *iohc) {
    JsonDocument doc;

    doc["type"] = "Cozy";
    doc["from"] = bytesToHexString(iohc->payload.packet.header.target, 3);
    doc["to"] = bytesToHexString(iohc->payload.packet.header.source, 3);
    doc["cmd"] = to_hex_str(iohc->payload.packet.header.cmd).c_str();
    doc["_data"] = bytesToHexString(iohc->payload.buffer + 9, iohc->buffer_length - 9);
    if (remoteMap) {
        if (const auto *map = remoteMap->find(iohc->payload.packet.header.source)) {
            doc["remote"] = map->name;
        }
    }

    if (iohc->payload.packet.header.CtrlByte1.asStruct.Protocol == 1 &&
        iohc->payload.packet.header.cmd == 0x00) {
        uint16_t main =
                (iohc->payload.packet.msg.p0x00_14.main[0] << 8) |
                iohc->payload.packet.msg.p0x00_14.main[1];
        const char *action = "unknown";
        switch (main) {
            case 0x0000: action = "open"; break;
            case 0xC800: action = "close"; break;
            case 0xD200: action = "stop"; break;
            case 0xD803: action = "vent"; break;
            case 0x6400: action = "force"; break;
            default: break;
        }
        doc["type"] = "1W";
        doc["action"] = action;
    }

    std::string message;
    size_t messageSize = serializeJson(doc, message);
#if defined(MQTT)
    mqttClient.publish(MQTT_PREFIX "Frame", 1, false, message.c_str(), messageSize);
    mqttClient.publish((mqtt_discovery_topic + "/sensor/" MQTT_ID_PREFIX "frame/state").c_str(), 0, false, message.c_str(), messageSize);
#endif
    return false;
}

/**
 * @deprecated
 * The function copies data from one `iohcPacket` object to another and stores it in an
 * array, returning true if successful and false if there are not enough buffers available.
 * 
 * @param iohc The `iohc` parameter in the `msgArchive` function is a pointer to an object of type
 * `IOHC::iohcPacket`. This object contains information such as buffer length, frequency, RSSI
 * (Received Signal Strength Indication), and payload data. The function `msgArchive` is
 * 
 * @return The function `msgArchive` returns a boolean value - `true` if the operation is successful
 * and `false` if there is a failure condition detected during the execution of the function.
 */
bool msgArchive(IOHC::iohcPacket *iohc) {
    if (radioPackets[nextPacket]) {
        delete radioPackets[nextPacket];
        radioPackets[nextPacket] = nullptr;
    }
    radioPackets[nextPacket] = new IOHC::iohcPacket;
    if (!radioPackets[nextPacket]) {
        Serial.printf("*** Malloc failed!\n");
        return false;
    }

    radioPackets[nextPacket]->buffer_length = iohc->buffer_length;
    radioPackets[nextPacket]->frequency = iohc->frequency;
    radioPackets[nextPacket]->rssi = iohc->rssi;

    for (uint8_t i = 0; i < iohc->buffer_length; i++)
        radioPackets[nextPacket]->payload.buffer[i] = iohc->payload.buffer[i];

    nextPacket += 1;
    Serial.printf("-> %d\r", nextPacket);
    if (nextPacket >= IOHC_INBOUND_MAX_PACKETS) {
        nextPacket = IOHC_INBOUND_MAX_PACKETS - 1;
        Serial.printf("*** Not enough buffers available. Please erase current ones\n");
        return false;
    }

    return true;
}

/**
 * @deprecated
 * The function `txUserBuffer` sends a packet using a radio instance based on the input command and
 * frequency.
 * 
 * @param cmd The `cmd` parameter is a pointer to a `Tokens` object. It seems like the `Tokens` class
 * has a method `size()` that returns the size of the object, and an `at()` method that retrieves a
 * specific element at a given index. The function `txUserBuffer`
 * 
 * @return In the provided code snippet, the `txUserBuffer` function returns `void`, which means it
 * does not return any value. Instead, it performs certain operations and then exits the function
 * without returning any specific value.
 */
void txUserBuffer(Tokens *cmd) {
    if (cmd->size() < 2) {
        Serial.printf("No packet to be sent!\n");
        return;
    }
    digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
    auto *packet = new iohcPacket;

    if (cmd->size() == 3)
        packet->frequency = frequencies[atoi(cmd->at(2).c_str()) - 1];
    else
        packet->frequency = 0;

    packet->buffer_length = hexStringToBytes(cmd->at(1), packet->payload.buffer);
    packet->repeatTime = 35;
    packet->repeat = 1;

    radioInstance->send(packet);
    digitalWrite(RX_LED, digitalRead(RX_LED) ^ 1);
}

void loop() {
    loopWebServer(); // For ESPAsyncWebServer, this is typically not needed.
}
