// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: JSON read errors checked.
// Modified by sqidram (2026) for Haven-io: no more hard-coded address: target heater given in the command or read from Cozy2W.json;
//   add/remove/list heaters; shared sending (sendTo); argument checks.
// Modified by sqidram (2026) for Haven-io (audit): bounded hex parsing (C2); setTemp sends tenths of a degree on 2 bytes and checks 7-28 (B1).
// Modified by sqidram (2026) for Haven-io (audit, quality): toggleRxLed(), size printed with %u.
// Modified by sqidram (2026) for Haven-io (audit, architecture): getInstance() with a local static, messages through the log API, silent file checks.
// Modified by sqidram (2026) for Haven-io: isKnown() (unknown devices heard on the radio).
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

#include "devices/cozy_2w.h"
#include <LittleFS.h>
#include "core/file_system.h"
#include "protocol/iohc_crypto.h"
#include "core/log_buffer.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cmath>

namespace IOHC {

    iohcCozyDevice2W::iohcCozyDevice2W() {
        gatewayAddress(gateway);
    }

    // haven-io (audit, architecture): created once, on the first call, even when two tasks ask at
    // the same time (C++ local static). Before: "if (!p) p = new ..." could create two of them.
    iohcCozyDevice2W *iohcCozyDevice2W::getInstance() {
        static iohcCozyDevice2W *const instance = [] {
            auto *created = new iohcCozyDevice2W();
            created->load();
            return created;
        }();
        return instance;
    }

    /**
    * @brief Forge a Cozy packet into iohcPacket. This is the function that is called when calling a command
    * @param packet * The IOHC packet to forge
    * @param toSend
    */
    void iohcCozyDevice2W::forgePacket(iohcPacket *packet, const std::vector<unsigned char> &toSend) {
        toggleRxLed();
        IOHC::relStamp = esp_timer_get_time();

        // Common Flags
        // 8 if protocol version is 0 else 10
        packet->payload.packet.header.CtrlByte1.asStruct.MsgLen = sizeof(_header) - 1;
        packet->payload.packet.header.CtrlByte1.asStruct.Protocol = 0;
        packet->payload.packet.header.CtrlByte1.asStruct.StartFrame = 1;
        packet->payload.packet.header.CtrlByte1.asStruct.EndFrame = 0;
        packet->payload.packet.header.CtrlByte2.asByte = 0;

        packet->payload.packet.header.CtrlByte1.asByte += toSend.size();
        memcpy(packet->payload.buffer + 9, toSend.data(), toSend.size());
        packet->buffer_length = toSend.size() + 9;

        packet->frequency = CHANNEL2;
        packet->repeatTime = 25;
        packet->repeat = 0;
    }

    bool iohcCozyDevice2W::involvesGateway(const address nodeSrc, const address nodeDst) const {
        return !memcmp(gateway, nodeSrc, 3) || !memcmp(gateway, nodeDst, 3);
    }

    // Target heaters: the address given as argument number argIndex, otherwise all those in Cozy2W.json.
    std::vector<iohcCozyDevice2W::Address> iohcCozyDevice2W::targets(Tokens *data, size_t argIndex) const {
        std::vector<Address> out;
        if (data && data->size() > argIndex) {
            Address a{};
            if (hexStringToBytes(data->at(argIndex), a.data(), a.size()) != a.size()) {
                logWarning("Invalid 2W address: %s", data->at(argIndex).c_str());
                return out;
            }
            out.push_back(a);
            return out;
        }
        for (const auto &d: devices) {
            Address a{};
            memcpy(a.data(), d._node, a.size());
            out.push_back(a);
        }
        if (out.empty())
            logWarning("No 2W device known: add one with new2W <address> <name>");
        return out;
    }

    // Sends the same command to each target heater, one after the other.
    void iohcCozyDevice2W::sendTo(const std::vector<Address> &to, uint8_t command,
                                  const std::vector<uint8_t> &toSend, bool endFrame) {
        if (to.empty()) return;

        std::vector<iohcPacket *> packets2send;
        for (const auto &target: to) {
            auto *packet = new iohcPacket;
            forgePacket(packet, toSend);
            packet->payload.packet.header.cmd = command;
            packet->payload.packet.header.CtrlByte1.asStruct.EndFrame = endFrame;
            memcpy(packet->payload.packet.header.source, gateway, 3);
            memcpy(packet->payload.packet.header.target, target.data(), 3);
            packets2send.push_back(packet);
        }
        memorizeSend.memorizedCmd = command;
        memorizeSend.memorizedData = toSend;

        toggleRxLed();
        _radioInstance->send(packets2send);
    }

    /// Emulates device button press
    void iohcCozyDevice2W::cmd(DeviceButton cmd, Tokens *data) {
        if (!_radioInstance) {
            logError("2W: no radio instance");
            _radioInstance = IOHC::iohcRadio::getInstance();
        }
        // Commands with a value: it is required (before: crash when it was missing).
        const bool needsValue = cmd == DeviceButton::setTemp || cmd == DeviceButton::setMode ||
                                cmd == DeviceButton::setPresence || cmd == DeviceButton::setWindow;
        if (needsValue && (!data || data->size() < 2)) {
            logWarning("Missing value, see the command list (help)");
            return;
        }
        // Address argument: after the value, if there is one.
        const size_t addressArg = needsValue ? 2 : 1;
        const uint8_t writePrivate = iohcDevice::SEND_WRITE_PRIVATE_0x20;

        switch (cmd) {
            case DeviceButton::associate:
                sendTo(targets(data, addressArg), iohcDevice::SEND_ASK_CHALLENGE_0x31, {}, true);
                break;
            case DeviceButton::powerOn:
                sendTo(targets(data, addressArg), writePrivate, {0x0C, 0x60, 0x01, 0x2C});
                break;
            case DeviceButton::setTemp: {
                const float temp = strtof(data->at(1).c_str(), nullptr);
                if (temp != 0.0f && (temp < 7.0f || temp > 28.0f)) {
                    logWarning("Temperature: 7.0 to 28.0 (0 = read the current one)");
                    return;
                }
                // haven-io (audit B1): tenths of a degree on 2 bytes, low byte first. Before,
                // only the low byte was sent: from 25.6 degrees it wrapped (28.0 -> 2.4).
                const auto tenths = static_cast<uint16_t>(lroundf(10 * temp));
                sendTo(targets(data, addressArg), writePrivate,
                       {0x0C, 0x61, 0x01, 0x03, static_cast<uint8_t>(tenths & 0xFF), static_cast<uint8_t>(tenths >> 8)});
                break;
            }
            case DeviceButton::setMode: {
                const char *dat = data->at(1).c_str();
                uint8_t mode = 0xFF;   // FF: read the current mode
                if (strcasecmp(dat, "auto") == 0) mode = 0x00;
                if (strcasecmp(dat, "manual") == 0) mode = 0x01;
                if (strcasecmp(dat, "prog") == 0) mode = 0x02;
                if (strcasecmp(dat, "off") == 0) mode = 0x04;
                sendTo(targets(data, addressArg), writePrivate, {0x0C, 0x61, 0x01, 0x00, mode});
                break;
            }
            case DeviceButton::setPresence: {
                const char *dat = data->at(1).c_str();
                uint8_t presence = 0xFF;
                if (strcasecmp(dat, "on") == 0) presence = 0x01;
                if (strcasecmp(dat, "off") == 0) presence = 0x00;
                sendTo(targets(data, addressArg), writePrivate, {0x0C, 0x61, 0x01, 0x10, presence});
                break;
            }
            case DeviceButton::setWindow: {
                const char *dat = data->at(1).c_str();
                uint8_t window = 0xFF;
                if (strcasecmp(dat, "open") == 0) window = 0x01;
                if (strcasecmp(dat, "close") == 0) window = 0x00;
                sendTo(targets(data, addressArg), writePrivate, {0x0C, 0x61, 0x01, 0x0E, window});
                break;
            }
            case DeviceButton::midnight:
                sendTo(targets(data, addressArg), writePrivate, {0x0c, 0x60, 0x01, 0x30});
                break;
        }
        IOHC::packetStamp = esp_timer_get_time();
    }

    bool iohcCozyDevice2W::addDevice(const address node, const std::string &name) {
        auto it = std::find_if(devices.begin(), devices.end(),
                               [&](const device &d) { return !memcmp(d._node, node, 3); });
        if (it != devices.end()) {
            it->_description = name;
        } else {
            device d;
            memcpy(d._node, node, 3);
            d._description = name;
            devices.push_back(d);
        }
        return save();
    }

    bool iohcCozyDevice2W::removeDevice(const address node) {
        auto it = std::remove_if(devices.begin(), devices.end(),
                                 [&](const device &d) { return !memcmp(d._node, node, 3); });
        if (it == devices.end()) return false;
        devices.erase(it, devices.end());
        return save();
    }

    bool iohcCozyDevice2W::isKnown(const address node) const {
        return std::any_of(devices.begin(), devices.end(),
                           [&](const device &d) { return !memcmp(d._node, node, sizeof(address)); });
    }

    void iohcCozyDevice2W::listDevices() const {
        logInfo("Gateway 2W address: %s", bytesToHexString(gateway, 3).c_str());
        if (devices.empty()) {
            logInfo("No 2W device known");
            return;
        }
        for (const auto &d: devices)
            logInfo("%s: %s", bytesToHexString(d._node, 3).c_str(), d._description.c_str());
    }

    /**
    * @brief Load Cozy 2W settings from file and store in _radioInstance.
    * @return True if successful false otherwise. This is a blocking call
    */
    bool iohcCozyDevice2W::load() {
        _radioInstance = iohcRadio::getInstance();
        if (!fileExists(COZY_2W_FILE)) {
            logWarning("2W Cozy devices file not available");
            return false;
        }
        logInfo("Loading Cozy 2W devices settings from %s", COZY_2W_FILE);

        fs::File f = LittleFS.open(COZY_2W_FILE, "r", true);
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, f);
        f.close();

        // haven-io: do not go on with a damaged file (from djbenbe, commit caf99c7)
        if (error) {
            logError("%s: failed to parse JSON: %s", COZY_2W_FILE, error.c_str());
            return false;
        }

        // { "aabbcc": { "description": "Salon" }, ... }
        for (JsonPair kv: doc.as<JsonObject>()) {
            device d;
            if (hexStringToBytes(kv.key().c_str(), d._node) != sizeof(d._node)) continue;
            d._description = kv.value()["description"] | "";
            devices.push_back(d);
        }
        logInfo("Loaded %u x 2W devices", static_cast<unsigned>(devices.size()));

        return true;
    }

    bool iohcCozyDevice2W::save() {
        fs::File f = LittleFS.open(COZY_2W_FILE, "w");
        if (!f) return false;

        JsonDocument doc;
        for (const auto &d: devices) {
            std::string key = bytesToHexString(d._node, sizeof(d._node));
            doc[key.c_str()]["description"] = d._description;
        }
        serializeJsonPretty(doc, f);
        f.close();

        return true;
    }
}
