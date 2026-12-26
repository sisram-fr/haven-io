// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): cmd() split into small shared functions (packet, sequence, 1W signature), old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: "repeat if no response" option applied when sending.
// Modified by sqidram (2026) for Haven-io (audit): unknown blind reported in the Log.
// Modified by sqidram (2026) for Haven-io: lock field (never read) and unused variable removed.
// Modified by sqidram (2026) for Haven-io (audit): invalid 1W.json entries skipped at load (bounded hex parsing); blind key no longer sent to MQTT.
// Modified by sqidram (2026) for Haven-io (audit): list of blinds behind a recursive lock (ListGuard), getRemotes() returns a copy; position/absolute require the percentage.
// Modified by sqidram (2026) for Haven-io (audit): mode4 variant as an argument, not the address (B4); restoreFrom (B6); no per-blind MQTT subscription (B8).
// Modified by sqidram (2026) for Haven-io (audit, quality): descriptionOf() (one blind search), pasted radio logs replaced by short notes, toggleRxLed().
// Modified by sqidram (2026) for Haven-io (audit, architecture): getInstance() with a local static, messages through the log API, silent file checks.
// Modified by sqidram (2026) for Haven-io: cover class and room of each blind (1W.json "device_class", "area"); one function publishes a blind to Home Assistant, also after a travel time change.
// Modified by sqidram (2026) for Haven-io: separate closing time (1W.json "travel_time_down"); sequence moved forward when a blind is new to this board's NVS (restored backup).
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

#include "devices/remote_1w.h"
#include "core/log_buffer.h"
#include <LittleFS.h>
#include "core/file_system.h"
#include <ArduinoJson.h>

#include "protocol/iohc_crypto.h"
#include <esp_system.h>
#include "display/oled.h"
#include "radio/ticker_us.h"
#include "core/nvs.h"
#include <cmath>
#include <algorithm>
#if defined(MQTT)
#include "network/mqtt.h"
#endif
#if defined(WEBSERVER)
#include "network/web_server.h"
#endif

namespace IOHC {
    static constexpr uint32_t DEFAULT_TRAVEL_TIME_SEC = 10;
    // haven-io: a blind unknown to this board's NVS comes from a backup (new board, NVS
    // erased). Its sequence may be behind the last one the blind accepted: move it forward
    // a little (a rolling code receiver accepts a few numbers ahead).
    static constexpr uint16_t RESTORED_SEQUENCE_MARGIN = 16;

    // haven-io (audit E1): the list of blinds is used by several tasks at once:
    // web and MQTT commands (async_tcp), USB console, radio callbacks and
    // positionTaskLoop (every second). Every access goes through this lock; it is
    // recursive because save() and the MQTT publications are called while it is held.
    // It also serializes save() (before: two overlapping saves raced on the same
    // /1W.json.tmp file, "Cannot rename; src is open").
    static SemaphoreHandle_t listMutex = xSemaphoreCreateRecursiveMutex();

    class ListGuard {
    public:
        ListGuard() { xSemaphoreTakeRecursive(listMutex, portMAX_DELAY); }
        ~ListGuard() { xSemaphoreGiveRecursive(listMutex); }
        ListGuard(const ListGuard &) = delete;
        ListGuard &operator=(const ListGuard &) = delete;
    };

    static void positionTaskLoop(void *arg) {
        auto *inst = static_cast<iohcRemote1W *>(arg);
        while (true) {
            inst->updatePositions();
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    static const char *remoteButtonToString(RemoteButton cmd) {
        switch (cmd) {
            case RemoteButton::Open: return "OPEN";
            case RemoteButton::Close: return "CLOSE";
            case RemoteButton::Stop: return "STOP";
            case RemoteButton::Vent: return "VENT";
            case RemoteButton::ForceOpen: return "FORCE";
            case RemoteButton::Position: return "POSITION";
            case RemoteButton::Absolute: return "ABSOLUTE";
            case RemoteButton::Pair: return "PAIR";
            case RemoteButton::Add: return "ADD";
            case RemoteButton::Remove: return "REMOVE";
            case RemoteButton::Mode1: return "MODE1";
            case RemoteButton::Mode2: return "MODE2";
            case RemoteButton::Mode3: return "MODE3";
            case RemoteButton::Mode4: return "MODE4";
            default: return "UNKNOWN";
        }
    }

    iohcRemote1W::iohcRemote1W() = default;

    // haven-io (audit, architecture): created once, on the first call, even when two tasks ask at
    // the same time (C++ local static). Before: "if (!p) p = new ..." could create two of them.
    iohcRemote1W* iohcRemote1W::getInstance() {
        static iohcRemote1W *const instance = [] {
            auto *created = new iohcRemote1W();
            created->load();
            xTaskCreatePinnedToCore(positionTaskLoop, "positionTracker", 4096,
                                    created, 1, nullptr, 1);
            return created;
        }();
        return instance;
    }

    void iohcRemote1W::forgePacket(iohcPacket* packet, uint16_t typn) {
        IOHC::relStamp = esp_timer_get_time();
        toggleRxLed();

        packet->payload.packet.header.CtrlByte1.asStruct.MsgLen = sizeof(_header) - 1;
        packet->payload.packet.header.CtrlByte1.asStruct.Protocol = 1;
        packet->payload.packet.header.CtrlByte1.asStruct.StartFrame = 1;
        packet->payload.packet.header.CtrlByte1.asStruct.EndFrame = 1;
        packet->payload.packet.header.CtrlByte2.asByte = 0;
        packet->payload.packet.header.CtrlByte2.asStruct.LPM = 1;
        // Broadcast Target
        uint16_t bcast = (typn << 6) + 0b111111;
        packet->payload.packet.header.target[0] = 0x00;
        packet->payload.packet.header.target[1] = bcast >> 8;
        packet->payload.packet.header.target[2] = bcast & 0x00ff;

        packet->frequency = CHANNEL2;
        packet->repeatTime = 40; //40ms
        packet->repeat = 4;

    }

    // ---- haven-io: helpers to build and send a 1W packet ----
    // Before, these steps were copied into each "case" of cmd() (6 HMAC computations,
    // 7 identical MQTT announcements). The content of the packets sent is unchanged.
    namespace {
        using Remote = iohcRemote1W::remote;

        // New packet for this virtual remote: header, broadcast target, source = us.
        iohcPacket *newPacketFrom(const Remote &r) {
            auto *packet = new iohcPacket;
            iohcRemote1W::forgePacket(packet, r.type[0]);
            for (size_t i = 0; i < sizeof(address); i++)
                packet->payload.packet.header.source[i] = r.node[i];
            return packet;
        }

        void writeSequence(const Remote &r, uint8_t sequence[2]) {
            sequence[0] = r.sequence >> 8;
            sequence[1] = r.sequence & 0x00ff;
        }

        // The sequence counter moves on after each send and is kept in memory (NVS).
        void advanceSequence(Remote &r) {
            r.sequence += 1;
            nvs_write_sequence(r.node, r.sequence);
        }

        // 1W signature: HMAC computed over "command + data" (frameLength bytes from cmd).
        void sign1W(iohcPacket *packet, Remote &r, uint8_t *sequence, uint8_t *hmacOut, size_t frameLength) {
            const uint8_t *cmdStart = &packet->payload.packet.header.cmd;
            std::vector<uint8_t> frame(cmdStart, cmdStart + frameLength);
            uint8_t hmac[16];
            iohcCrypto::create_1W_hmac(hmac, sequence, r.key, frame);
            memcpy(hmacOut, hmac, 6);
        }

        void finishPacket(iohcPacket *packet) {
            packet->buffer_length = packet->payload.packet.header.CtrlByte1.asStruct.MsgLen + 1;
            toggleRxLed();
        }

        void sendAndReport(iohcRadio *radio, Remote &r, std::vector<iohcPacket *> &packets, RemoteButton cmd) {
            radio->send(packets);
            display1WAction(r.node, remoteButtonToString(cmd), "TX", r.name.c_str());
            logDebug("%s position: %.0f%%", r.name.c_str(), r.positionTracker.getPosition());
            display1WPosition(r.node, r.positionTracker.getPosition(), r.name.c_str());
        }

        // Announces the blind state to Home Assistant (OPENING / CLOSING / STOP).
        void announceMovement(Remote &r, const char *state) {
#if defined(MQTT)
            std::string id = bytesToHexString(r.node, sizeof(r.node));
            publishCoverState(id, state);
            publishCoverPosition(id, r.positionTracker.getPosition());
            r.lastPublishedState = state;
            r.lastPublishedPosition = r.positionTracker.getPosition();
#else
            (void) r; (void) state;
#endif
        }

        // Starts the movement estimate towards a target position (0 = closed, 100 = open).
        void moveTowards(Remote &r, float target) {
            const float current = r.positionTracker.getPosition();
            if (target > current + 0.5f) {
                r.positionTracker.startOpening();
                r.movement = Remote::Movement::Opening;
                announceMovement(r, "OPENING");
            } else if (target < current - 0.5f) {
                r.positionTracker.startClosing();
                r.movement = Remote::Movement::Closing;
                announceMovement(r, "CLOSING");
            } else {
                r.positionTracker.stop();
                r.movement = Remote::Movement::Idle;
            }
            r.targetPosition = target;
        }

        // Percentage given after the device: position <device> <0-100> (checked by cmd()).
        int percentArgument(Tokens *data) {
            return std::clamp(atoi(data->at(2).c_str()), 0, 100);
        }
    }

    // 0x2E (pairing) and 0x39 (unpairing) packets: same shape, only the command byte changes.
    // 0x2e: 0x1120 + target broadcast + source + 0x2e00 + sequence + hmac
    // 0x39: 0x1c00 + target broadcast + source + 0x3900 + sequence + hmac
    static void sendLearnPacket(iohcRadio *radio, iohcRemote1W::remote &r, RemoteButton cmd, uint8_t cmdByte) {
        std::vector<iohcPacket *> packets2send;
        auto *packet = newPacketFrom(r);
        packets2send.push_back(packet);
        packet->payload.packet.header.CtrlByte1.asStruct.MsgLen += sizeof(_p0x2e);
        packet->payload.packet.header.cmd = cmdByte;
        packet->payload.packet.msg.p0x2e.data = 0x00;
        writeSequence(r, packet->payload.packet.msg.p0x2e.sequence);
        advanceSequence(r);
        sign1W(packet, r, packet->payload.packet.msg.p0x2e.sequence, packet->payload.packet.msg.p0x2e.hmac, 2);
        finishPacket(packet);
        sendAndReport(radio, r, packets2send, cmd);
    }

    void iohcRemote1W::cmd(RemoteButton cmd, Tokens* data) {
        if (!data || data->size() < 2) {
            logWarning("Missing device, see list1W");
            return;
        }
        // haven-io (audit E5): the percentage is required (before: the command name was read as 0 %).
        if ((cmd == RemoteButton::Position || cmd == RemoteButton::Absolute) && data->size() < 3) {
            logWarning("Usage: position|absolute <device> <0-100>");
            return;
        }
        std::string description = data->at(1).c_str();
        ListGuard guard;

        auto it = std::find_if( remotes.begin(), remotes.end(),  [&] ( const remote &r  ) {
                 return description == r.description;
              } );

        if (it == remotes.end()) {
            logWarning("1W device not found: %s", description.c_str());
            return;
        }

        remote& r = *it;
        r.positionTracker.update();

        // Emulates remote button press
        switch (cmd) {
            case RemoteButton::Pair:
                sendLearnPacket(_radioInstance, r, cmd, 0x2e);
                r.paired = true;
                break;

            case RemoteButton::Remove:
                sendLearnPacket(_radioInstance, r, cmd, 0x39);
                r.paired = false;
                break;

            case RemoteButton::Add: {
                // 0x30: 0x1100 + target broadcast + source + 0x3000 + ???  (sends our key, encrypted)
                std::vector<iohcPacket *> packets2send;
                auto *packet = newPacketFrom(r);
                packets2send.push_back(packet);
                packet->payload.packet.header.CtrlByte1.asStruct.MsgLen += sizeof(_p0x30);
                packet->payload.packet.header.cmd = 0x30;

                uint8_t encKey[16];
                memcpy(encKey, r.key, 16);
                iohcCrypto::encrypt_1W_key(r.node, encKey);
                memcpy(packet->payload.packet.msg.p0x30.enc_key, encKey, 16);

                packet->payload.packet.msg.p0x30.man_id = r.manufacturer;
                packet->payload.packet.msg.p0x30.data = 0x01;
                writeSequence(r, packet->payload.packet.msg.p0x30.sequence);
                advanceSequence(r);
                finishPacket(packet);
                sendAndReport(_radioInstance, r, packets2send, cmd);
                r.paired = true;
                break;
            }

            default: {
                // 0x00: 0x1600 + target broadcast + source + 0x00 + Originator + ACEI + Main Param + FP1 + FP2 + sequence + hmac
                std::vector<iohcPacket *> packets2send;
                auto *packet = newPacketFrom(r);
                packets2send.push_back(packet);

                packet->payload.packet.header.cmd = 0x00;
                packet->payload.packet.msg.p0x00_14.origin = 0x01; // Command Source Originator is: 0x01 User
                setAcei(packet->payload.packet.msg.p0x00_14.acei, 0x43);
                auto &mainParam = packet->payload.packet.msg.p0x00_14.main;

                switch (cmd) {
                    // Main Parameter of cmd 0x00: Open/Close/Stop/Ventilation
                    case RemoteButton::Open:
                        mainParam[0] = 0x00; mainParam[1] = 0x00;
                        r.positionTracker.startOpening();
                        r.movement = remote::Movement::Opening;
                        r.targetPosition = 100.0f;
                        announceMovement(r, "OPENING");
                        break;
                    case RemoteButton::Close:
                        mainParam[0] = 0xc8; mainParam[1] = 0x00;
                        r.positionTracker.startClosing();
                        r.movement = remote::Movement::Closing;
                        r.targetPosition = 0.0f;
                        announceMovement(r, "CLOSING");
                        break;
                    case RemoteButton::Stop:
                        mainParam[0] = 0xd2; mainParam[1] = 0x00;
                        r.positionTracker.stop();
                        r.movement = remote::Movement::Idle;
                        r.targetPosition = r.positionTracker.getPosition();
                        announceMovement(r, "STOP");
                        break;
                    case RemoteButton::Vent:
                        mainParam[0] = 0xd8; mainParam[1] = 0x03;
                        break;
                    case RemoteButton::ForceOpen:
                        mainParam[0] = 0x64; mainParam[1] = 0x00;
                        break;
                    case RemoteButton::Position: {
                        // "io" position: 0 = open ... 200 = closed
                        const int percent = percentArgument(data);
                        mainParam[0] = static_cast<uint8_t>((100 - percent) * 2);
                        mainParam[1] = 0x00;
                        moveTowards(r, static_cast<float>(percent));
                        break;
                    }
                    case RemoteButton::Absolute: {
                        const int percent = percentArgument(data);
                        const uint16_t val = static_cast<uint16_t>(percent * 0x0200);
                        mainParam[0] = val >> 8;
                        mainParam[1] = val & 0xFF;
                        moveTowards(r, 100.0f - percent);
                        break;
                    }
                    case RemoteButton::Mode1: {
                        // Seen on a real remote: fast = command 0x01 (4 frames), fp2 incremented each time;
                        // slow = 0x01 followed by 0x00 with main 0xD200. Every 9 presses it also sends a 0x20.
                        packet->payload.packet.header.cmd = 0x01;
                        packet->payload.packet.msg.p0x01_13.main = 0x00;
                        packet->payload.packet.msg.p0x01_13.fp1 = 0x01; // seen on a real remote (0x02 on an Izymo receiver)
                        packet->payload.packet.msg.p0x01_13.fp2 = r.sequence & 0xFF;
                        break;
                    }
                    case RemoteButton::Mode2: {
                        // Seen on a real remote: press then release, both command 0x01 with fp1 = 2 (4 frames
                        // each), fp2 incremented each time.
                        packet->payload.packet.header.cmd = 0x01;
                        packet->payload.packet.msg.p0x01_13.main = 0x00;
                        packet->payload.packet.msg.p0x01_13.fp1 = 0x02;
                        packet->payload.packet.msg.p0x01_13.fp2 = r.sequence & 0xFF;
                        break;
                    }
                    case RemoteButton::Mode3: {
                        // Light or up/down.
                        // WARNING: no "main" value is written here; the packet goes out with main = 0x0000,
                        // which means "open". Original behaviour, kept as is.
                        // Seen on a real remote: command 0x00 to the "light" group (fp1 0x80), then 0x00
                        // to every device, then 0x00 to "light" again (4 frames each).
                        break;
                    }
                    case RemoteButton::Mode4: {
                        // Seen on a real remote: command 0x00, main 0xD200, fp1 0x20, then either fp2 0xCD
                        // with data 2E00 or fp2 0xCC with data A200. Every 9 presses it also sends a 0x20.
                        packet->payload.packet.header.cmd = 0x00;
                        packet->payload.packet.msg.p0x00_16.main[0] = 0xd2;
                        packet->payload.packet.msg.p0x00_16.main[1] = 0x00;
                        packet->payload.packet.msg.p0x00_16.fp1 = 0x20;
                        packet->payload.packet.msg.p0x00_16.fp2 = 0xCD;
                        packet->payload.packet.msg.p0x00_16.data[0] = 0x2E;
                        packet->payload.packet.msg.p0x00_16.data[1] = 0x00;
                        // haven-io (audit B4): the second variant (FP2 CC, data A200) is chosen with
                        // "mode4 <device> 2". The same remote was seen sending both.
                        // Before, it depended on the last byte of the address (0x1B, a remote of the
                        // original author).
                        if (data->size() > 2 && data->at(2) == "2") {
                            packet->payload.packet.msg.p0x00_16.fp2 = 0xCC;
                            packet->payload.packet.msg.p0x00_16.data[0] = 0xA2;
                        }
                        break;
                    }
                    default: // Unknown command: nothing is sent
                        delete packet;
                        return;
                }

                // Length, sequence and signature depending on the packet shape
                auto &header = packet->payload.packet.header;
                auto &msg = packet->payload.packet.msg;
                if (r.type[0] == 0 && (cmd == RemoteButton::Mode1 || cmd == RemoteButton::Mode2)) {
                    header.CtrlByte1.asStruct.MsgLen += sizeof(_p0x01_13);
                    writeSequence(r, msg.p0x01_13.sequence);
                    sign1W(packet, r, msg.p0x01_13.sequence, msg.p0x01_13.hmac, 5 + 1);
                } else if (r.type[0] == 0 && cmd == RemoteButton::Mode4) {
                    header.CtrlByte1.asStruct.MsgLen += sizeof(_p0x00_16);
                    writeSequence(r, msg.p0x00_16.sequence);
                    sign1W(packet, r, msg.p0x00_16.sequence, msg.p0x00_16.hmac, 8 + 1);
                } else {
                    header.CtrlByte1.asStruct.MsgLen += sizeof(_p0x00_14);
                    writeSequence(r, msg.p0x00_14.sequence);
                    sign1W(packet, r, msg.p0x00_14.sequence, msg.p0x00_14.hmac, 6 + 1);
                }
                advanceSequence(r);

                // haven-io: 1W has no acknowledgement. If the "repeat" option is
                // ticked for this blind, send more repeats (from djbenbe, commit a36e0a3).
                if (r.repeatOnNoResponse) {
                    packet->repeat = 8;
                    packet->repeatTime = 40;
                    logInfo("1W repeatOnNoResponse active for %s: repeats=%u",
                                  r.name.c_str(), packet->repeat);
                }
                finishPacket(packet);
                sendAndReport(_radioInstance, r, packets2send, cmd);
                break;
            }
        }
        this->save(); // Save sequence number
    }

   bool iohcRemote1W::load() {
        _radioInstance = iohcRadio::getInstance();

        if (fileExists(IOHC_1W_REMOTE))
            logInfo("Loading 1W remote settings from %s", IOHC_1W_REMOTE);
        else {
            logWarning("1W remote file not available");
            return false;
        }

        fs::File f = LittleFS.open(IOHC_1W_REMOTE, "r");
        JsonDocument doc;

        DeserializationError error = deserializeJson(doc, f);

        if (error) {
            logError("1W.json: failed to parse JSON: %s", error.c_str());
            f.close();
            return false;
        }
        f.close();

        // Iterate through the JSON object
        bool updateFile = false;
        std::vector<remote> loadedRemotes;
        for (JsonPair kv: doc.as<JsonObject>()) {
            remote r;
            auto jobj = kv.value().as<JsonObject>();
            uint8_t btmp[2];
            // haven-io (audit): an entry with a wrong address, key, sequence or type
            // is skipped instead of crashing the board or reading past a buffer.
            const char *keyText = jobj["key"] | "";
            const char *sequenceText = jobj["sequence"] | "";
            if (hexStringToBytes(kv.key().c_str(), r.node) != sizeof(r.node) ||
                hexStringToBytes(keyText, r.key) != sizeof(r.key) ||
                hexStringToBytes(sequenceText, btmp) != sizeof(btmp) ||
                jobj["type"].as<JsonArray>().size() == 0) {
                logWarning("1W.json: invalid entry skipped: %s", kv.key().c_str());
                continue;
            }
            uint16_t file_seq = (btmp[0] << 8) + btmp[1];
            r.sequence = file_seq;

            uint16_t nvs_seq;
            if (nvs_read_sequence(r.node, &nvs_seq)) {
                if (nvs_seq > r.sequence) {
                    r.sequence = nvs_seq;
                    updateFile = true;
                }
            } else {
                r.sequence += RESTORED_SEQUENCE_MARGIN;
                updateFile = true;
                logInfo("1W %s: restored, sequence moved forward to %04X", kv.key().c_str(),
                        static_cast<unsigned>(r.sequence));
            }
            // Persist the highest value back to NVS
            nvs_write_sequence(r.node, r.sequence);
            JsonArray jarr = jobj["type"];
            // Reserve space in the vector to avoid useless allocations

            r.type.reserve(jarr.size());

            // Iterate through the JSON  type array
            for (auto && i : jarr) {
                r.type.push_back(i.as<uint8_t>());
            }


            r.manufacturer = jobj["manufacturer_id"].as<uint8_t>();
            r.description = jobj["description"].as<std::string>();


            if (jobj["name"].is<std::string>()) {
                r.name = jobj["name"].as<std::string>();
            } else {
                r.name = r.description;
                updateFile = true;
            }

            if (jobj["travel_time"].is<uint32_t>()) {
                r.travelTime = jobj["travel_time"].as<uint32_t>();
            } else {
                r.travelTime = DEFAULT_TRAVEL_TIME_SEC;
                updateFile = true;
            }
            // haven-io: files written before have one time for both ways.
            r.travelTimeDown = jobj["travel_time_down"].is<uint32_t>() ? jobj["travel_time_down"].as<uint32_t>()
                                                                         : r.travelTime;
            if (jobj["paired"].is<bool>()) {
                r.paired = jobj["paired"].as<bool>();
            } else {
                r.paired = false;
                updateFile = true;
            }
            if (jobj["repeatOnNoResponse"].is<bool>()) {
                r.repeatOnNoResponse = jobj["repeatOnNoResponse"].as<bool>();
            } else {
                r.repeatOnNoResponse = false;
            }
            // haven-io: optional, files written before have neither (shutter, no room).
            if (jobj["device_class"].is<std::string>() && isCoverClass(jobj["device_class"].as<std::string>())) {
                r.deviceClass = jobj["device_class"].as<std::string>();
            }
            if (jobj["area"].is<std::string>()) {
                r.area = jobj["area"].as<std::string>();
            }
            r.positionTracker.setTravelTimes(r.travelTime, r.travelTimeDown);
            if (jobj["position"].is<float>() || jobj["position"].is<int>()) {
                r.positionTracker.setPosition(
                    std::clamp(jobj["position"].as<float>(), 0.0f, 100.0f));
            } else {
                r.positionTracker.setPosition(0.0f);
                updateFile = true;
            }
            r.lastPublishedPosition = r.positionTracker.getPosition();
            r.lastSavedPosition = r.positionTracker.getPosition();

            loadedRemotes.push_back(r);
        }

        ListGuard guard;
        remotes = loadedRemotes;
        logInfo("Loaded %u x 1W remotes", static_cast<unsigned>(remotes.size()));
        // Ensure JSON reflects the latest sequence values and persist defaults
        if (updateFile) {
            this->save();
        }
        return true;
    }

    // haven-io (audit B6): restore of a backup (web upload, already checked). Under the
    // list lock, so that a position save cannot write the old list over the new file
    // between the replacement and the reload.
    bool iohcRemote1W::restoreFrom(const char *uploadedFile) {
        ListGuard guard;
        removeFile(IOHC_1W_REMOTE);
        if (!LittleFS.rename(uploadedFile, IOHC_1W_REMOTE)) {
            removeFile(uploadedFile);
            return false;
        }
        return load();
    }

   bool iohcRemote1W::save() {
        ListGuard guard;
        if (remotes.empty()) {
            logWarning("Refusing to save empty 1W remote list to %s", IOHC_1W_REMOTE);
            return false;
        }

        constexpr const char *tempFile = "/1W.json.tmp";
        constexpr const char *backupFile = "/1W.json.bak";
        removeFile(tempFile);
        fs::File f = LittleFS.open(tempFile, "w");
        if (!f) {
            logError("Failed to open temporary 1W settings file %s", tempFile);
            return false;
        }
        JsonDocument doc;
        for (const auto&r: remotes) {
            auto jobj = doc[bytesToHexString(r.node, sizeof(r.node))].to<JsonObject>();
            jobj["key"] = bytesToHexString(r.key, sizeof(r.key));

            uint8_t btmp[2];
            btmp[1] = r.sequence & 0x00ff;
            btmp[0] = r.sequence >> 8;

            jobj["sequence"] = bytesToHexString(btmp, sizeof(btmp));

            auto jarr = jobj["type"].to<JsonArray>();
            for (uint8_t i : r.type)
                jarr.add(i);

            jobj["manufacturer_id"] = r.manufacturer;
            jobj["description"] = r.description;
            jobj["name"] = r.name;

            jobj["travel_time"] = r.travelTime;
            jobj["travel_time_down"] = r.travelTimeDown;
            jobj["position"] =
                static_cast<int>(std::round(r.positionTracker.getPosition()));

            jobj["paired"] = r.paired;
            jobj["repeatOnNoResponse"] = r.repeatOnNoResponse;
            jobj["device_class"] = r.deviceClass;
            if (!r.area.empty()) jobj["area"] = r.area;
        }
        const size_t written = serializeJson(doc, f);
        f.flush();
        f.close();
        if (written == 0) {
            removeFile(tempFile);
            logError("Failed to serialize 1W settings");
            return false;
        }

        removeFile(backupFile);
        if (fileExists(IOHC_1W_REMOTE) &&
            !LittleFS.rename(IOHC_1W_REMOTE, backupFile)) {
            removeFile(tempFile);
            logError("Failed to back up 1W settings file");
            return false;
        }
        if (!LittleFS.rename(tempFile, IOHC_1W_REMOTE)) {
            logError("Failed to replace 1W settings file");
            removeFile(tempFile);
            if (fileExists(backupFile)) {
                LittleFS.rename(backupFile, IOHC_1W_REMOTE);
            }
            return false;
        }
        removeFile(backupFile);

        return true;
    }

// haven-io (audit E1): a copy taken under the lock, safe to read from any task.
std::vector<iohcRemote1W::remote> iohcRemote1W::getRemotes() const {
    ListGuard guard;
    return remotes;
}

// haven-io (audit, quality): the blind whose radio address is id (6 hex digits, any
// case), or an empty string. Before, this search was written out 9 times.
std::string iohcRemote1W::descriptionOf(const std::string &id) const {
    std::string wanted = id;
    std::transform(wanted.begin(), wanted.end(), wanted.begin(), ::tolower);
    ListGuard guard;
    for (const auto &r : remotes) {
        if (bytesToHexString(r.node, sizeof(r.node)) == wanted) return r.description;
    }
    return {};
}

    bool iohcRemote1W::addRemote(const std::string &name) {
        ListGuard guard;
        remote r{};

        // Generate unique address
        bool unique = false;
        while (!unique) {
            for (uint8_t i = 0; i < sizeof(r.node); i++)
                r.node[i] = esp_random() & 0xff;
            unique = std::none_of(remotes.begin(), remotes.end(), [&](const remote &e){
                return memcmp(e.node, r.node, sizeof(r.node)) == 0;
            });
        }

        // Generate random key
        for (uint8_t &b : r.key)
            b = esp_random() & 0xff;

        r.sequence = 1;
        r.type = {0, 0};
        r.manufacturer = 2;
        r.name = name;
        r.travelTime = DEFAULT_TRAVEL_TIME_SEC;
        r.travelTimeDown = DEFAULT_TRAVEL_TIME_SEC;
        r.paired = false;
        r.repeatOnNoResponse = false;

        // Generate unique description
        const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        std::string desc;
        do {
            desc.clear();
            for (int i = 0; i < 4; ++i)
                desc.push_back(letters[esp_random() % 26]);
        } while (std::any_of(remotes.begin(), remotes.end(), [&](const remote &e){
            return e.description == desc;
        }));
        r.description = desc;

        r.positionTracker.setTravelTimes(r.travelTime, r.travelTimeDown);
        remotes.push_back(r);
        nvs_write_sequence(r.node, r.sequence);
        save();
        // haven-io (audit B8): no per-blind subscription: the havenio/+/... wildcards
        // (onMqttConnect) already cover it; both together could deliver a command twice.
        publishToHomeAssistant(r);
        return true;
    }

    bool iohcRemote1W::removeRemote(const std::string &description) {
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return false;
        }
        if (it->paired) {
            logWarning("Device is paired. Unpair it before removing it.");
            return false;
        }
        std::string id = bytesToHexString(it->node, sizeof(it->node));
#if defined(MQTT)
        if (mqttClient.connected()) {
            removeDiscovery(id);
            mqttClient.publish((MQTT_PREFIX + id + "/travel_time").c_str(), 0, true, "", 0);
            mqttClient.publish((MQTT_PREFIX + id + "/travel_time_down").c_str(), 0, true, "", 0);
        }
#endif
        remotes.erase(it);
        save();
        return true;
    }

    bool iohcRemote1W::renameRemote(const std::string &description, const std::string &name) {
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return false;
        }
        it->name = name;
        save();
        publishToHomeAssistant(*it);
        return true;
    }

    void iohcRemote1W::handleRemoteAction(RemoteButton cmd, const std::string &description) {
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return;
        }
        remote &r = *it;
        r.positionTracker.update();

        switch (cmd) {
            case RemoteButton::Open:
                r.positionTracker.startOpening();
                r.movement = remote::Movement::Opening;
                r.targetPosition = 100.0f;
#if defined(MQTT)
                {
                    std::string id = bytesToHexString(r.node, sizeof(r.node));
                    publishCoverState(id, "OPENING");
                    publishCoverPosition(id, r.positionTracker.getPosition());
                    r.lastPublishedState = "OPENING";
                    r.lastPublishedPosition = r.positionTracker.getPosition();
                }
#endif
                break;
            case RemoteButton::Close:
                r.positionTracker.startClosing();
                r.movement = remote::Movement::Closing;
                r.targetPosition = 0.0f;
#if defined(MQTT)
                {
                    std::string id = bytesToHexString(r.node, sizeof(r.node));
                    publishCoverState(id, "CLOSING");
                    publishCoverPosition(id, r.positionTracker.getPosition());
                    r.lastPublishedState = "CLOSING";
                    r.lastPublishedPosition = r.positionTracker.getPosition();
                }
#endif
                break;
            case RemoteButton::Stop:
                r.positionTracker.stop();
                r.movement = remote::Movement::Idle;
                r.targetPosition = r.positionTracker.getPosition();
#if defined(MQTT)
                {
                    std::string id = bytesToHexString(r.node, sizeof(r.node));
                    publishCoverState(id, "STOP");
                    publishCoverPosition(id, r.positionTracker.getPosition());
                    r.lastPublishedState = "STOP";
                    r.lastPublishedPosition = r.positionTracker.getPosition();
                }
#endif
                break;
            default:
                break;
        }
    }

    bool iohcRemote1W::setTravelTime(const std::string &description, uint32_t travelTime,
                                     uint32_t travelTimeDown) {
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return false;
        }
        it->travelTime = travelTime;
        it->travelTimeDown = travelTimeDown;
        it->positionTracker.setTravelTimes(travelTime, travelTimeDown);
        save();
        publishToHomeAssistant(*it);  // haven-io: before, Home Assistant kept the old travel time
        return true;
    }

    bool iohcRemote1W::isCoverClass(const std::string &deviceClass) {
        static const char *const classes[] = {"shutter", "blind", "shade", "awning", "curtain",
                                              "window", "garage", "gate", "door", "damper"};
        return std::any_of(std::begin(classes), std::end(classes),
                           [&](const char *c) { return deviceClass == c; });
    }

    bool iohcRemote1W::setDeviceClass(const std::string &description, const std::string &deviceClass) {
        if (!isCoverClass(deviceClass)) {
            logWarning("Unknown blind type %s", deviceClass.c_str());
            return false;
        }
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return false;
        }
        it->deviceClass = deviceClass;
        save();
        publishToHomeAssistant(*it);
        return true;
    }

    bool iohcRemote1W::setArea(const std::string &description, const std::string &area) {
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return false;
        }
        it->area = area;
        save();
        publishToHomeAssistant(*it);
        return true;
    }

    void iohcRemote1W::publishToHomeAssistant(const remote &r) {
#if defined(MQTT)
        if (!mqttClient.connected()) return;
        publishBlindDiscovery({bytesToHexString(r.node, sizeof(r.node)), r.name.empty() ? r.description : r.name,
                               r.deviceClass, r.area, r.travelTime, r.travelTimeDown});
#else
        (void) r;
#endif
    }

    bool iohcRemote1W::setRepeatOnNoResponse(const std::string &description, bool repeatOnNoResponse) {
        ListGuard guard;
        auto it = std::find_if(remotes.begin(), remotes.end(), [&](const remote &e) {
            return e.description == description;
        });
        if (it == remotes.end()) {
            logWarning("Device %s not found", description.c_str());
            return false;
        }
        it->repeatOnNoResponse = repeatOnNoResponse;
        save();
        return true;
    }

    void iohcRemote1W::updatePositions() {
        ListGuard guard;
        for (auto &r : remotes) {
            r.positionTracker.update();

            float pos = r.positionTracker.getPosition();
            bool moving = r.positionTracker.isMoving();

            if (r.targetPosition >= 0.0f) {
                if (r.movement == remote::Movement::Opening && pos >= r.targetPosition) {
                    pos = r.targetPosition;
                    r.positionTracker.setPosition(pos);
                    r.positionTracker.stop();
                    moving = false;
                } else if (r.movement == remote::Movement::Closing && pos <= r.targetPosition) {
                    pos = r.targetPosition;
                    r.positionTracker.setPosition(pos);
                    r.positionTracker.stop();
                    moving = false;
                }
                if (!moving) {
                    r.targetPosition = -1.0f;
                }
            }

            if (moving) {
                display1WPosition(r.node, pos, r.name.c_str());
#if defined(MQTT) || defined(WEBSERVER)
                std::string id = bytesToHexString(r.node, sizeof(r.node));
#endif
#if defined(MQTT)
                const char *state = r.movement == remote::Movement::Opening ? "OPENING" : "CLOSING";
                if (state != r.lastPublishedState) {
                    publishCoverState(id, state);
                    r.lastPublishedState = state;
                }
#endif
#if defined(MQTT) || defined(WEBSERVER)
                if (fabs(pos - r.lastPublishedPosition) >= 1.0f) {
#if defined(MQTT)
                    publishCoverPosition(id, pos);
#endif
#if defined(WEBSERVER)
                    broadcastDevicePosition(id.c_str(), static_cast<int>(pos));
#endif
                }
                r.lastPublishedPosition = pos;
#endif
            } else {
#if defined(MQTT) || defined(WEBSERVER)
                std::string id = bytesToHexString(r.node, sizeof(r.node));
#endif
#if defined(MQTT)
                const char *state = "STOP";
                if (r.movement == remote::Movement::Opening) {
                    state = pos >= 99.5f ? "OPEN" : "STOP";
                } else if (r.movement == remote::Movement::Closing) {
                    state = pos <= 0.5f ? "CLOSE" : "STOP";
                }
                if (state != r.lastPublishedState) {
                    publishCoverState(id, state);
                    r.lastPublishedState = state;
                }
#endif
                if (r.lastPublishedPosition != pos) {
                    display1WPosition(r.node, pos, r.name.c_str());
#if defined(MQTT) || defined(WEBSERVER)
                    if (fabs(pos - r.lastPublishedPosition) >= 1.0f) {
#if defined(MQTT)
                        publishCoverPosition(id, pos);
#endif
#if defined(WEBSERVER)
                        broadcastDevicePosition(id.c_str(), static_cast<int>(pos));
#endif
                    }
#endif
                    r.lastPublishedPosition = pos;
                }
                r.movement = remote::Movement::Idle;
                if (fabs(pos - r.lastSavedPosition) >= 1.0f) {
                    save();
                    r.lastSavedPosition = pos;
                }
            }
        }
    }
}
