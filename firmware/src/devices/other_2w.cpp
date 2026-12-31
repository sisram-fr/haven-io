// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: JSON read errors checked; extra printf arguments removed; scanMode targets the given address, scanDump result in the web Log.
// Modified by sqidram (2026) for Haven-io: no more hard-coded address (board: gatewayAddress; target device: given in the command);
//   discover2A (replay of a frame recorded at the original author's home), fake0, ack and Other2W.json (never used) removed.
// Modified by sqidram (2026) for Haven-io (audit): bounded hex parsing (C2).
// Modified by sqidram (2026) for Haven-io (audit, quality): toggleRxLed().
// Modified by sqidram (2026) for Haven-io (audit, architecture): getInstance() with a local static, messages through the log API.
// Modified by sqidram (2026) for Haven-io (security note S4): a discovery opens the time window for the answers (system table).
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

#include "devices/other_2w.h"
#include "protocol/iohc_crypto.h"
#include "radio/iohc_radio.h"
#include "core/log_buffer.h"
#include "devices/system_table.h"
#include <esp_timer.h>
#include <string>
#include <vector>

namespace IOHC {

    iohcOtherDevice2W::iohcOtherDevice2W() {
        gatewayAddress(gateway);
    }

    // haven-io (audit, architecture): created once, on the first call, even when two tasks ask at
    // the same time (C++ local static). Before: "if (!p) p = new ..." could create two of them.
    iohcOtherDevice2W *iohcOtherDevice2W::getInstance() {
        static iohcOtherDevice2W *const instance = [] {
            auto *created = new iohcOtherDevice2W();
            created->_radioInstance = iohcRadio::getInstance();
            created->initializeValid();
            return created;
        }();
        return instance;
    }

    // io-homecontrol standard broadcast address (all 2W devices).
    static const address kBroadcast = {0x00, 0xFF, 0xFB};

    void iohcOtherDevice2W::forgePacket(iohcPacket *packet, const std::vector<uint8_t> &toSend, size_t typn) {
        toggleRxLed();
        IOHC::relStamp = esp_timer_get_time();

        packet->payload.packet.header.CtrlByte1.asByte = 0;
        packet->payload.packet.header.CtrlByte1.asStruct.MsgLen = sizeof(_header) - 1;
        packet->payload.packet.header.CtrlByte1.asStruct.StartFrame = 1;

        packet->payload.packet.header.cmd = SEND_DISCOVER_REMOTE_0x2A;
        packet->payload.packet.header.CtrlByte2.asByte = 0;
        packet->payload.packet.header.CtrlByte2.asStruct.Prio = 1;

        // Group target 0x0000xx (xx = typn); commands that target a device replace it.
        packet->payload.packet.header.target[0] = 0x00;
        packet->payload.packet.header.target[1] = typn >> 8;
        packet->payload.packet.header.target[2] = typn & 0xff;

        packet->payload.packet.header.CtrlByte1.asByte += toSend.size();
        memcpy(packet->payload.buffer + 9, toSend.data(), toSend.size());
        packet->buffer_length = toSend.size() + 9;

        packet->frequency = CHANNEL2;
        packet->repeatTime = 50;
        packet->repeat = 0;
    }

    // Reads the address (6 hex digits) given as argument number index; message in the Log otherwise.
    static bool readAddress(Tokens *data, size_t index, address out, const char *usage) {
        if (!data || data->size() <= index || hexStringToBytes(data->at(index), out, sizeof(address)) != sizeof(address)) {
            logWarning("Usage: %s", usage);
            return false;
        }
        return true;
    }

    void iohcOtherDevice2W::cmd(Other2WButton cmd, Tokens *data) {
        switch (cmd) {
            case Other2WButton::discovery: {
                // 0x2A request sent to each group address 0x000000 to 0x0000FE.
                std::vector<iohcPacket *> packets2send;
                for (size_t group = 0; group < 255; group++) {
                    auto *packet = new iohcPacket;
                    forgePacket(packet, {}, group);
                    memcpy(packet->payload.packet.header.source, gateway, 3);
                    packet->repeatTime = 250; // Slow down discovery loop
                    packets2send.push_back(packet);
                }
                toggleRxLed();
                iohcSystemTable::getInstance()->openDiscovery(static_cast<uint32_t>(esp_timer_get_time() / 1000));
                _radioInstance->send(packets2send);
                break;
            }
            case Other2WButton::getName: {
                address target{};
                if (!readAddress(data, 1, target, "getName <address>")) return;

                auto *packet = new iohcPacket;
                forgePacket(packet, {}, 0);
                packet->payload.packet.header.cmd = SEND_GET_NAME_0x50;
                memcpy(packet->payload.packet.header.source, gateway, 3);
                memcpy(packet->payload.packet.header.target, target, 3);

                toggleRxLed();
                _radioInstance->send(packet);
                break;
            }
            case Other2WButton::custom: {
                // Tries each valid ACEI code (command 0x00) on the given device.
                address target{};
                if (!readAddress(data, 1, target, "custom <address>")) return;

                std::vector<uint8_t> toSend = {0x01, 0x47, 0xc8, 0x00, 0x00, 0x00};
                std::vector<iohcPacket *> packets2send;
                for (int acei = 0; acei < 256; acei++) {
                    AceiUnion ACEI{};
                    ACEI.asByte = acei;
                    // Only other ACEI are valids, other give answer: 0xFE 0x58
                    if (!ACEI.asStruct.isvalid || ACEI.asStruct.service != 0) continue;

                    toSend[1] = acei;

                    auto *packet = new iohcPacket;
                    forgePacket(packet, toSend, 0);
                    packet->payload.packet.header.cmd = 0x00;
                    packet->payload.packet.header.CtrlByte2.asStruct.LPM = 1;
                    memcpy(packet->payload.packet.header.source, gateway, 3);
                    memcpy(packet->payload.packet.header.target, target, 3);
                    packets2send.push_back(packet);
                }
                memorizeOther2W.memorizedData = toSend;
                memorizeOther2W.memorizedCmd = 0x00;
                toggleRxLed();
                _radioInstance->send(packets2send);
                break;
            }
            case Other2WButton::custom60: {
                // Private write 0x60 with a value (0 to 255) on the given device.
                address target{};
                if (!readAddress(data, 1, target, "custom60 <address> <value 0-255>")) return;
                if (data->size() < 3) {
                    logWarning("Usage: custom60 <address> <value 0-255>");
                    return;
                }
                const std::vector<uint8_t> toSend = {0x0C, 0x60, 0x01,
                    static_cast<uint8_t>(strtoul(data->at(2).c_str(), nullptr, 10))};

                auto *packet = new iohcPacket;
                forgePacket(packet, toSend, 0);
                packet->payload.packet.header.cmd = iohcDevice::SEND_WRITE_PRIVATE_0x20;
                memcpy(packet->payload.packet.header.source, gateway, 3);
                memcpy(packet->payload.packet.header.target, target, 3);
                memorizeOther2W.memorizedData = toSend;
                memorizeOther2W.memorizedCmd = iohcDevice::SEND_WRITE_PRIVATE_0x20;

                toggleRxLed();
                _radioInstance->send(packet);
                break;
            }
            case Other2WButton::discover28: {
                // 0x28 discovery request sent 10 times to the broadcast address.
                std::vector<iohcPacket *> packets2send;
                for (size_t i = 0; i < 10; i++) {
                    auto *packet = new iohcPacket;
                    forgePacket(packet, {}, 0);
                    packet->payload.packet.header.cmd = iohcDevice::SEND_DISCOVER_0x28;
                    packet->payload.packet.header.CtrlByte1.asStruct.EndFrame = 1;
                    packet->payload.packet.header.CtrlByte2.asStruct.LPM = 1;
                    memcpy(packet->payload.packet.header.source, gateway, 3);
                    memcpy(packet->payload.packet.header.target, kBroadcast, 3);
                    packets2send.push_back(packet);
                }
                memorizeOther2W.memorizedData = {};
                memorizeOther2W.memorizedCmd = iohcDevice::SEND_DISCOVER_0x28;
                toggleRxLed();
                _radioInstance->send(packets2send);
                break;
            }
            case Other2WButton::checkCmd: {
                std::vector<uint8_t> toSend;
                uint8_t special12[] = {
                    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16,
                    0x17, 0x18, 0x19, 0x20, 0x21
                };
                uint8_t specacei[] = {0x01, 0xe7, 0x00, 0x00, 0x00, 0x00};

                uint8_t counter = 0;
                std::vector<iohcPacket *> packets2send;
                for (const auto &command: mapValid) {
                    if (command.second == 0 || (command.second == 5 && command.first != 0x19)) {
                        counter++;

                        // 0x00,  0x01, 0x03, 0x0a, 0x0c, 0x19, 0x1e, 0x20, 0x23, 0x28, 0x2a(12), 0x2c, 0x2e, 0x31, 0x32(16), 0x36, 0x38(6), 0x39, 0x3c(6), 0x46(9), 0x48(9), 0x4a(18), 0x4b
                        // ,0x50, 0x52(16), 0x54, 0x56, 0x60(21), 0x64(2), 0x6e(9), 0x6f(9), 0x71, 0x73(3), 0x80, 0x82(21), 0x84, 0x86, 0x88, 0x8a(18), 0x8b(1), 0x8e, 0x90, 0x92(16), 0x94, 0x96(12), 0x98

                        if (command.first == 0x00 || command.first == 0x01 || command.first == 0x0B || command.first ==
                            0x0E || command.first == 0x23 || command.first == 0x2A || command.first == 0x1E)
                            toSend.assign(specacei, specacei + 6);
                        if (command.first == 0x8B || command.first == 0x19)
                            toSend.assign(special12, special12 + 1);
                        if (command.first == 0x04) toSend.assign(special12, special12 + 14);
                        uint8_t special03[] = {0x03, 0x00, 0x00};
                        if (command.first == 0x03 || command.first == 0x73)
                            toSend.assign(special03, special03 + 3);
                        uint8_t special0C[] = {0xD8, 0x00, 0x00, 0x00};
                        if (command.first == 0x0C)
                            toSend.assign(special0C, special0C + 4);
                        uint8_t special0D[] = {0x05, 0xaa, 0x0d, 0x00, 0x00};
                        if (command.first == 0x0D)
                            toSend.assign(special0D, special0D + 5);
                        if (command.first == 0x64 || command.first == 0x14)
                            toSend.assign(special12, special12 + 2);
                        if (command.first == 0x2A || command.first == 0x96)
                            toSend.assign(special12, special12 + 12);
                        if (command.first == 0x38 || command.first == 0x3C || command.first == 0x3D)
                            toSend.assign(special12, special12 + 6);
                        if (command.first == 0x32 || command.first == 0x52 || command.first == 0x92)
                            toSend.assign(special12, special12 + 16);
                        if (command.first == 0x46 || command.first == 0x48 || command.first == 0x6E || command.first == 0x6F)
                            toSend.assign(special12, special12 + 9);
                        if (command.first == 0x4A || command.first == 0x8A)
                            toSend.assign(special12, special12 + 18);
                        if (command.first == 0x60 || command.first == 0x82)
                            toSend.assign(special12, special12 + 21);

                        auto *packet = new iohcPacket;
                        packets2send.push_back(packet);
                        forgePacket(packet, toSend, 0);
                        packet->payload.packet.header.cmd = command.first;
                        memorizeOther2W.memorizedCmd = packet->payload.packet.header.cmd;

                        packet->payload.packet.header.CtrlByte1.asStruct.StartFrame = 1;
                        packet->payload.packet.header.CtrlByte1.asStruct.EndFrame = 0;
                        packet->payload.packet.header.CtrlByte2.asStruct.LPM = 1;
                        packet->payload.packet.header.CtrlByte2.asStruct.Prio = 1;

                        memcpy(packet->payload.packet.header.source, gateway, 3);
                        memcpy(packet->payload.packet.header.target, scanTarget, 3);

                        packet->repeatTime = 250; // Slow down discover loop
                    }
                    toSend.clear();
                }
                logDebug("valid %u", counter);
                toggleRxLed();

                _radioInstance->send(packets2send);

                break;
            }
        } // switch (cmd)
    }

    /* Initialise all valids commands for scanMode(checkCmd), other arent implemented in 2W devices
     00 04 - 01 04 - 03 04 - 0a 0D - 0c 0D - 19 1a - 1e fe - 20 21 - 23 24 - 28 29 - 2a(12) 2b - 2c 2d - 2e 2f - 31 3c - 32(16) 33 - 36 37 - 38(6) 32 - 39 fe - 3c(6) 3d - 46(9) 47 - 48(9) 49 - 4a(18) 4b
     50 51 - 52(16) 53 - 54 55 - 56 57 - 60(21) .. - 64(2) 65 - 6e(9) fe - 6f(9) .. - 71 72 - 73(3) .. - 80 81 - 82(21) .. - 84  85 - 86 87 - 88 89 - 8a(18) 8c - 8b(1) 8c - 8e .. - 90 91 - 92(16) 93 - 94 95 - 96(12) 97 - 98 99
    */
    void iohcOtherDevice2W::initializeValid() {
        const std::vector<uint8_t> valid = {
            0x00, 0x01, 0x03, 0x0a, 0x0c, 0x19, 0x1e, 0x20, 0x23, 0x28, 0x2a, 0x2c, 0x2e, 0x31, 0x32, 0x36, 0x38, 0x39,
            0x3c, 0x46, 0x48, 0x4a, 0x4b,
            0x50, 0x52, 0x54, 0x56, 0x60, 0x64, 0x6e, 0x6f, 0x71, 0x73, 0x80, 0x82, 0x84, 0x86, 0x88, 0x8a, 0x8b, 0x8e,
            0x90, 0x92, 0x94, 0x96, 0x98,
            //Not in firmware 02 0e 25 30 34 3a 3d 58
            0x02, 0x0b, 0x0e, 0x14, 0x16, 0x25, 0x30, 0x34, 0x3a, 0x3d, 0x58
        };

        mapValid.clear();
        for (uint8_t key: valid) {
            mapValid[key] = 0;
        }
    }

    /**
    * @brief Dump the scan result to the console for debugging purposes.
    */
    // haven-io: the result also goes to the web interface Log (before: serial port only).
    // For each tested command: answer received (code), AUTH (the device asks for authentication),
    // NRDY (not ready), 00 (no answer).
    void iohcOtherDevice2W::scanDump() {
        auto emit = [](const std::string &line) {
            logInfo("%s", line.c_str());
        };
        emit(std::string("Scan result for ") + bytesToHexString(scanTarget, sizeof(scanTarget)) + ":");

        uint8_t count = 0;
        uint8_t answered = 0;
        std::string line;
        char item[12];

        for (auto &it: mapValid) {
            if (it.second == 0x08) continue;
            if (it.second == 0x3C)
                snprintf(item, sizeof(item), "%2.2x=AUTH ", it.first);
            else if (it.second == 0x80)
                snprintf(item, sizeof(item), "%2.2x=NRDY ", it.first);
            else
                snprintf(item, sizeof(item), "%2.2x=%2.2x ", it.first, it.second);
            if (it.second != 0) answered++;
            line += item;
            count++;
            if (count % 8 == 0) {
                emit(line);
                line.clear();
            }
        }
        if (!line.empty()) emit(line);

        emit(std::to_string(answered) + " of " + std::to_string(count) + " commands answered");
    }
}
