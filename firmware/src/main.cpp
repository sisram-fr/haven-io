// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit): the main loop yields for 10 ms (core 1 was running at 100%).
// Modified by sqidram (2026) for Haven-io (cleanup): frame reception split into small functions (msgRcvd), old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: time zone and boot reason in the log.
// Modified by sqidram (2026) for Haven-io: no more hard-coded address or name in 2W answers (board address, GATEWAY_NAME);
//   msgArchive, txUserBuffer and never-used declarations removed; never-read frame fields (delayed, lock) removed.
// Modified by sqidram (2026) for Haven-io (audit): console task (Cmd::startConsole); discovery topic read through mqttDiscoveryTopic().
// Modified by sqidram (2026) for Haven-io (audit): "from" and "to" of 2W frames were swapped (B2).
// Modified by sqidram (2026) for Haven-io (audit, quality): addressReply() for 2W replies, toggleRxLed(), message on the screen when LittleFS is missing, comments translated, IRAM_ATTR removed from task code.
// Modified by sqidram (2026) for Haven-io (audit, architecture): messages through the log API (key material on the serial port only), ESP-IDF messages kept with their level.
// Modified by sqidram (2026) for Haven-io: power saving on battery (loadPowerSave, powerSaveTick).
// Modified by sqidram (2026) for Haven-io: truncated 2W frames ignored (hasFrameData) before reading their data.
// Modified by sqidram (2026) for Haven-io (security note S4): 0x2B answers kept only during a discovery started here, and only when complete.
// Modified by sqidram (2026) for Haven-io: heard devices remembered for the screen (its pages start once the devices are loaded), one Home Assistant event per remote press, radio signal level in the MQTT frame, 1W button decoded in one place; own frames heard back are ignored; unknown devices, discovered devices and remote signal sent to Home Assistant.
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
#include "devices/heard_devices.h"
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
#include "display/oled.h"
#include "core/power_saver.h"


extern "C" {
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
}

bool publishMsg(IOHC::iohcPacket *iohc);
bool msgRcvd(IOHC::iohcPacket *iohc);

// haven-io: frame sent -> "TX" event on MQTT, then usual processing
static bool publishTxMsg(IOHC::iohcPacket *iohc) {
#if defined(MQTT)
    publishRadioLogEvent(iohc, "TX");
#endif
    return publishMsg(iohc);
}

uint8_t keyCap[16] = {};

IOHC::iohcRadio *radioInstance;

IOHC::iohcSystemTable *sysTable;
IOHC::iohcRemote1W *remote1W;
IOHC::iohcCozyDevice2W *cozyDevice2W;
IOHC::iohcOtherDevice2W *otherDevice2W;
IOHC::iohcRemoteMap *remoteMap;

uint32_t frequencies[] = FREQS2SCAN;
constexpr uint8_t kNumScanFrequencies =
    static_cast<uint8_t>(sizeof(frequencies) / sizeof(frequencies[0]));

using namespace IOHC;

// Messages of the ESP-IDF framework ("[  123][E][file.cpp:45] ..."): printed on the
// serial port and kept in the log, with the level read from their letter.
int log_to_buffer_and_serial(const char *format, va_list args) {
    char buf[256];
    vsnprintf(buf, sizeof(buf), format, args);
    const char *mark = strstr(buf, "][");
    const char letter = mark ? mark[2] : 'I';
    const LogLevel level = letter == 'E' ? LogLevel::Error : letter == 'W' ? LogLevel::Warning : LogLevel::Info;
    if (letter != 'D' && letter != 'V') addLogMessage(level, String(buf));
    return Serial.printf("%s", buf);
}

// haven-io: reason for the last boot, written to the log (from djbenbe, commit 705b405)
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

    Serial.begin(SERIALSPEED);  // serial connection for debug and manual input
    setenv("TZ", TIME_ZONE, 1);  // haven-io: time zone before any synchronisation
    tzset();
    esp_log_set_vprintf(log_to_buffer_and_serial);
    {
        const esp_reset_reason_t resetReason = esp_reset_reason();
        logInfo("Boot reset reason: %s (code=%d)", resetReasonName(resetReason), static_cast<int>(resetReason));
    }
    esp_log_level_set("*", ESP_LOG_WARN);     // haven-io: was DEBUG; set ESP_LOG_DEBUG to diagnose

    logInfo("Firmware version: %s", firmwareVersion());


    initDisplay(); // Init OLED display
    loadPowerSave();  // haven-io: power saving on battery (setting)

    pinMode(RX_LED, OUTPUT); // Blink this LED
    digitalWrite(RX_LED, 1);

    // Mount LittleFS filesystem.
    // haven-io (audit, quality): before, a failure stopped setup() without a word on the
    // screen. The usual cause is a board flashed without its file system (web pages).
    if (!LittleFS.begin()) {
        logError("LittleFS: mount failed. Flash the file system too (pio run -t uploadfs), then restart.");
        displayAlert("No file system", "Flash it, restart");
        return;
    }
    logInfo("LittleFS mounted successfully");
    nvs_init();

    // Load 1W device definitions before starting network services so
    // that /api/devices can immediately return the configured remotes.
    remote1W = IOHC::iohcRemote1W::getInstance();

    radioInstance = IOHC::iohcRadio::getInstance();
    radioInstance->start(kNumScanFrequencies, frequencies, 0, msgRcvd, publishTxMsg);

    sysTable = IOHC::iohcSystemTable::getInstance();

    cozyDevice2W = IOHC::iohcCozyDevice2W::getInstance();
    otherDevice2W = IOHC::iohcOtherDevice2W::getInstance();
    remoteMap = IOHC::iohcRemoteMap::getInstance();
    setDisplayDevicesReady();  // haven-io: the screen pages can now read the blinds and remotes

    Cmd::createCommands();

    // Initialize network services after devices are ready
    initWifi();
    initVersionInfo();
#if defined(MQTT)
    initMqtt();
#endif
    Cmd::startConsole();  // haven-io (audit E3): own task, no longer in the esp_timer task


    logInfo("Startup completed. Type help to see what you can do!");
    toggleRxLed();
}

// haven-io (audit, quality): addresses of a reply (before: two memcpy written out 6 times).
// The reply goes back to the sender of the received frame, from "from".
static void addressReply(iohcPacket *reply, const iohcPacket *received, const uint8_t *from) {
    memcpy(reply->payload.packet.header.source, from, sizeof(reply->payload.packet.header.source));
    memcpy(reply->payload.packet.header.target, received->payload.packet.header.source,
           sizeof(reply->payload.packet.header.target));
}

/**
* @brief Creates a iohcPacket with the given data to send.
* @param packet * The packet you want to forge
* @param toSend The data that will be added to the packet
*/
void forgePacket(iohcPacket* packet, const std::vector<uint8_t> &toSend) {
    toggleRxLed();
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
}

// ---- haven-io: radio frame reception ----
// Before, everything was in a single 400-line switch in msgRcvd(). It is split
// into small functions per command family; the behaviour is unchanged.

// True when the frame carries at least `bytes` data bytes after the header. A truncated
// frame is ignored instead of being handled with the zeros left in the buffer.
static bool hasFrameData(const IOHC::iohcPacket *iohc, size_t bytes) {
    if (iohc->buffer_length >= sizeof(_header) + bytes) return true;
    logWarning("Frame %2.2X too short (%u bytes, %u expected): ignored", iohc->payload.packet.header.cmd,
               static_cast<unsigned>(iohc->buffer_length), static_cast<unsigned>(sizeof(_header) + bytes));
    return false;
}

// Records the sender's address and writes "Command received from ..." to the log.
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
    logInfo("Command received from %s (%s)", deviceId.c_str(), deviceName.c_str());
}

// 2W: device pairing (discovery, key transfer)
static void handle2WPairing(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case iohcDevice::RECEIVED_DISCOVER_0x28: {
            logInfo("2W pairing asked");
            if (!Cmd::pairMode) break;

            // Answer: ff c0, board address, manufacturer (0x0b OverKiz, 0x0c Atlantic), cc 00 00
            const uint8_t *gw = cozyDevice2W->gateway;
            std::vector<uint8_t> toSend = {0xff, 0xc0, gw[0], gw[1], gw[2], 0x0b, 0xcc, 0x00, 0x00};

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_DISCOVER_ANSWER_0x29;

            addressReply(packet, iohc, cozyDevice2W->gateway);

            packet->repeat = 0;

            toggleRxLed();
            radioInstance->send(packet);
            break;
        }
        case iohcDevice::RECEIVED_DISCOVER_ANSWER_0x29: {
            logInfo("2W device wants to be paired");
            if (!Cmd::pairMode || !hasFrameData(iohc, 9)) break;

            std::vector<uint8_t> deviceAsked;
            deviceAsked.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 18);
            logDebug("2W device asked: %s", bytesToHexString(deviceAsked.data(), deviceAsked.size()).c_str());
            logInfo("Sending SEND_DISCOVER_ACTUATOR_0x2C");

            std::vector<uint8_t> toSend = {};

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = iohcDevice::SEND_DISCOVER_ACTUATOR_0x2C;

            addressReply(packet, iohc, iohc->payload.packet.header.target);

            packet->repeat = 1;

            radioInstance->send(packet);
            toggleRxLed();
            break;
        }
        case iohcDevice::RECEIVED_DISCOVER_REMOTE_ANSWER_0x2B: {
            // haven-io (security note S4): kept only after a discovery started here, and only
            // when the frame holds the whole answer (anyone in radio range can send one).
            if (!sysTable->acceptsAnswers(static_cast<uint32_t>(esp_timer_get_time() / 1000)) ||
                !hasFrameData(iohc, offsetof(IOHC::_p0x2b, tstamp))) {
                logDebug("0x2B answer ignored (no discovery running, or too short)");
                break;
            }
            sysTable->addObject(iohc->payload.packet.header.source, iohc->payload.packet.msg.p0x2b.backbone,
                                iohc->payload.packet.msg.p0x2b.actuator, iohc->payload.packet.msg.p0x2b.manufacturer,
                                iohc->payload.packet.msg.p0x2b.info);
#if defined(MQTT)
            publishDiscoveredDevices();  // haven-io: "Discovered devices" sensor in Home Assistant
#endif
            break;
        }
        case iohcDevice::RECEIVED_DISCOVER_ACTUATOR_0x2C: {
            logInfo("2W actuator ack asked");
            if (!Cmd::pairMode) break;

            std::vector<uint8_t> toSend = {};

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_DISCOVER_ACTUATOR_ACK_0x2D;

            addressReply(packet, iohc, iohc->payload.packet.header.target);

            packet->repeat = 0;

            radioInstance->send(packet);
            toggleRxLed();
            break;
        }
        case iohcDevice::RECEIVED_LAUNCH_KEY_TRANSFERT_0x38: {
            logInfo("2W key transfer asked after command %2.2X", iohc->payload.packet.header.cmd);
            if (!Cmd::pairMode || !hasFrameData(iohc, 6)) break;

            std::vector<uint8_t> key_transfert;
            key_transfert.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 15);

            logDebug("2W key transfer data: %s", bytesToHexString(key_transfert.data(), key_transfert.size()).c_str());
            std::vector<uint8_t> data = {IOHC::iohcDevice::SEND_ASK_CHALLENGE_0x31}; //0x38
            unsigned char initial_value[16];
            constructInitialValue(data, initial_value, data.size(), key_transfert, nullptr);
            logDebug("2) Initial value used for key encryption: %s", bytesToHexString(initial_value, sizeof(initial_value)).c_str());

            AES_init_ctx(&ctx, transfert_key);
            uint8_t encrypted_key[16];
            AES_ECB_encrypt(&ctx, initial_value);
            //  XORing transfert_key
            for (int i = 0; i < 16; i++) {
                encrypted_key[i] = initial_value[i] ^ transfert_key[i];
            }
            // Key material: serial port only (logDebug), never on the web page or syslog.
            logDebug("2) Encrypted 2-way key to be sent with SEND_KEY_TRANSFERT_0x32: %s", bytesToHexString(encrypted_key, sizeof(encrypted_key)).c_str());
            std::vector<uint8_t> toSend;
            toSend.assign(encrypted_key, encrypted_key + 16);

            auto* packet = new iohcPacket;
            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = IOHC::iohcDevice::SEND_KEY_TRANSFERT_0x32;
            cozyDevice2W->memorizeSend.memorizedCmd = IOHC::iohcDevice::SEND_KEY_TRANSFERT_0x32;

            addressReply(packet, iohc, iohc->payload.packet.header.target);

            packet->repeat = 0;

            radioInstance->send(packet);
            toggleRxLed();
            break;
        }
        default:
            break;
    }
}

// 2W: private writes and answer to the authentication "challenge"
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
            if (cozyDevice2W->involvesGateway(iohc->payload.packet.header.source, iohc->payload.packet.header.target)
                && hasFrameData(iohc, 6)) {
                AES_init_ctx(&ctx, transfert_key);

                // IVdata is the challenge with commandId put on start
                std::vector<uint8_t> challengeAsked;
                challengeAsked.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 15);
                const size_t lastSendCmd = IOHC::lastSendCmd.load();
                logInfo("Challenge asked after last sent command %2.2X (memorized command %2.2X)",
                        static_cast<unsigned>(lastSendCmd), static_cast<unsigned>(cozyDevice2W->memorizeSend.memorizedCmd));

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

                addressReply(packet, iohc, iohc->payload.packet.header.target);

                packet->repeatTime = 6;
                packet->repeat = 1;

                // Logged before the send: once queued, the packet belongs to the radio (freed after use).
                logDebug("Challenge response %2.2X: %s", packet->payload.packet.header.cmd,
                         bytesToHexString(initial_value, dataLen).c_str());
                radioInstance->send(packet);

                toggleRxLed();
            }
            break;
        }
        default:
            break;
    }
}

// 1W command frame (protocol 1, command 0x00): the name of the button pressed ("open"…),
// or nullptr for any other frame.
static const char *oneWayButtonName(const IOHC::iohcPacket *iohc) {
    if (iohc->payload.packet.header.CtrlByte1.asStruct.Protocol != 1 || iohc->payload.packet.header.cmd != 0x00) {
        return nullptr;
    }
    const uint16_t main = (iohc->payload.packet.msg.p0x00_14.main[0] << 8) | iohc->payload.packet.msg.p0x00_14.main[1];
    switch (main) {
        case 0x0000: return "open";
        case 0xC800: return "close";
        case 0xD200: return "stop";
        case 0xD803: return "vent";
        case 0x6400: return "force";
        default:     return "unknown";
    }
}

// Commands 0x00/0x01/0x03/0x19: linked 1W remote (RemoteMap) or other 2W device
static void handleActuatorCommand(IOHC::iohcPacket *iohc) {
    if (const char *action = oneWayButtonName(iohc)) {
        std::string shown(action);
        std::transform(shown.begin(), shown.end(), shown.begin(), ::toupper);
        display1WAction(iohc->payload.packet.header.source, shown.c_str(), "RX");
        if (const auto *map = remoteMap ? remoteMap->find(iohc->payload.packet.header.source) : nullptr) {
            IOHC::RemoteButton btn;
            bool recognized = true;
            if (!strcmp(action, "open")) btn = IOHC::RemoteButton::Open;
            else if (!strcmp(action, "close")) btn = IOHC::RemoteButton::Close;
            else if (!strcmp(action, "stop")) btn = IOHC::RemoteButton::Stop;
            else if (!strcmp(action, "vent")) btn = IOHC::RemoteButton::Vent;
            else if (!strcmp(action, "force")) btn = IOHC::RemoteButton::ForceOpen;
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
}

// 2W: gateway name request (0x50) and answer (0x51)
static void handleNameExchange(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case iohcDevice::RECEIVED_GET_NAME_0x50: {
            if (cozyDevice2W->involvesGateway(iohc->payload.packet.header.source, iohc->payload.packet.header.target)) {
            // Gateway name (GATEWAY_NAME, 16 characters at most); before, "MY_GATEWAY" hard-coded.
            const char *name = GATEWAY_NAME;
            std::vector<uint8_t> toSend(name, name + std::min<size_t>(strlen(name), 16));
            toSend.resize(16);

            auto* packet = new iohcPacket;

            forgePacket(packet, toSend);

            packet->payload.packet.header.cmd = 0x51;

            addressReply(packet, iohc, cozyDevice2W->gateway);

            packet->repeat = 0;

            radioInstance->send(packet);
            toggleRxLed();
            }
            break;
        }
        case 0x51: {
            if (!hasFrameData(iohc, 16)) break;
            std::vector<uint8_t> nameReceived;
            nameReceived.assign(iohc->payload.buffer + 9, iohc->payload.buffer + 25);

            std::string name;
            for (char byte: nameReceived) name += static_cast<char>(std::toupper(static_cast<unsigned char>(byte)));
            logInfo("2W name received: %s", name.c_str());
            break;
        }
        default:
            break;
    }
}

// 2W: answers recorded during "scan" mode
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
            if (Cmd::scanMode && hasFrameData(iohc, 1)) {
                otherDevice2W->memorizeOther2W = {};
                otherDevice2W->mapValid[IOHC::lastSendCmd] = iohc->payload.buffer[9];
            }
            break;
        }
        default:
            break;
    }
}

// 1W: remote learning (key, pairing mode, MAC check)
static void handle1WLearning(IOHC::iohcPacket *iohc) {
    switch (iohc->payload.packet.header.cmd) {
        case 0x30: {
            for (uint8_t idx = 0; idx < 16; idx++)
                keyCap[idx] = iohc->payload.packet.msg.p0x30.enc_key[idx];

            iohcCrypto::encrypt_1W_key((const uint8_t *) iohc->payload.packet.header.source, (uint8_t *) keyCap);
            // Key material: serial port only (logDebug), never on the web page or syslog.
            logDebug("CLEAR KEY: %s", bytesToHexString(keyCap, sizeof(keyCap)).c_str());
            break;
        }
        case 0X2E: {
            logInfo("1W learning mode");
            break;
        }
        case 0x39: {
            if (keyCap[0] == 0) break;
            uint8_t hmac[16];
            std::vector<uint8_t> frame(&iohc->payload.packet.header.cmd, &iohc->payload.packet.header.cmd + 2);
            iohcCrypto::create_1W_hmac(hmac, iohc->payload.packet.msg.p0x39.sequence, keyCap, frame);
            logDebug("MAC: %s", bytesToHexString(hmac, 6).c_str());
            break;
        }
        default:
            break;
    }
}

// haven-io: a frame whose sender is this board (its 2W address, or the 1W address it
// uses for one of its blinds) is its own send heard back (echo, repeater): not another
// device. Before, such frames created fake devices.
static bool isOwnFrame(const IOHC::iohcPacket *iohc) {
    IOHC::address gateway{};
    IOHC::iohcDevice::gatewayAddress(gateway);
    const IOHC::address &source = iohc->payload.packet.header.source;
    if (memcmp(source, gateway, sizeof(gateway)) == 0) return true;
    return remote1W && !remote1W->descriptionOf(bytesToHexString(source, sizeof(source))).empty();
}

bool msgRcvd(IOHC::iohcPacket *iohc) {
    if (isOwnFrame(iohc)) {
        logDebug("RX: own frame ignored (%s)", bytesToHexString(iohc->payload.packet.header.source, 3).c_str());
        return false;
    }
#if defined(MQTT)
    publishRadioLogEvent(iohc, "RX");  // haven-io: frame received -> "RX" event
#endif
    logIncomingFrame(iohc);

    // haven-io: remembered for the screen (signal level, last button, when).
    {
        const char *button = oneWayButtonName(iohc);
        char command[8];
        snprintf(command, sizeof(command), "cmd %02X", iohc->payload.packet.header.cmd);
        const IOHC::address &source = iohc->payload.packet.header.source;
        const bool linkedRemote = remoteMap && remoteMap->find(source);
        const std::string sourceHex = bytesToHexString(source, sizeof(source));
        const auto discoveredList = sysTable->entries();  // copy
        const bool discovered = std::any_of(discoveredList.begin(), discoveredList.end(),
                                            [&](const auto &e) { return e.first == sourceHex; });
        const bool known = linkedRemote || (cozyDevice2W && cozyDevice2W->isKnown(source)) || discovered;
        const bool newPress = IOHC::recordHeard(source, iohc->rssi, button ? button : command, known);
#if defined(MQTT)
        // A linked remote's button, once per press: its event entity and signal level in Home Assistant.
        if (newPress && linkedRemote) {
            if (button && strcmp(button, "unknown") != 0) publishRemoteEvent(sourceHex, button);
            if (iohc->rssi != 0) publishRemoteSignal(sourceHex, iohc->rssi);
        }
#else
        (void) newPress;
#endif
    }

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
            logInfo("Received unknown command %02X", iohc->payload.packet.header.cmd);
            return false;
    }

    publishMsg(iohc);
    return true;
}

// Publishes a received or sent frame as JSON on MQTT (when connected). Always returns false.
bool publishMsg(IOHC::iohcPacket *iohc) {
    JsonDocument doc;

    doc["type"] = "Cozy";
    // haven-io (audit B2): "from" is the sender (source), "to" the receiver (target); they were swapped.
    doc["from"] = bytesToHexString(iohc->payload.packet.header.source, 3);
    doc["to"] = bytesToHexString(iohc->payload.packet.header.target, 3);
    doc["cmd"] = to_hex_str(iohc->payload.packet.header.cmd).c_str();
    doc["_data"] = bytesToHexString(iohc->payload.buffer + 9, iohc->buffer_length - 9);
    if (remoteMap) {
        if (const auto *map = remoteMap->find(iohc->payload.packet.header.source)) {
            doc["remote"] = map->name;
        }
    }

    if (const char *action = oneWayButtonName(iohc)) {
        doc["type"] = "1W";
        doc["action"] = action;
    }
    if (iohc->rssi != 0) doc["rssi"] = iohc->rssi;  // haven-io: signal level of a received frame (dBm)

    std::string message;
    size_t messageSize = serializeJson(doc, message);
#if defined(MQTT)
    mqttClient.publish(MQTT_PREFIX "Frame", 1, false, message.c_str(), messageSize);
    mqttClient.publish((mqttDiscoveryTopic() + "/sensor/" MQTT_ID_PREFIX "frame/state").c_str(), 0, false, message.c_str(), messageSize);
#endif
    return false;
}

void loop() {
    loopWebServer();
    powerSaveTick();  // haven-io: battery checked every few seconds
    // haven-io: yield for 10 ms. Without a pause, this loop kept core 1 at 100%.
    vTaskDelay(pdMS_TO_TICKS(10));
}
