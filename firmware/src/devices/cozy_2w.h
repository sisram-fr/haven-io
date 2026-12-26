// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: no more hard-coded address (board: gatewayAddress; heaters: Cozy2W.json, added with new2W).
// Modified by sqidram (2026) for Haven-io (audit, architecture): singleton pointer removed (local static).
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

#ifndef COZY_2W_DEVICE_H
#define COZY_2W_DEVICE_H

#include <array>
#include <string>
#include <vector>
#include "radio/iohc_radio.h"
#include "devices/iohc_device.h"
#include "core/tokens.h"

#define COZY_2W_FILE  "/Cozy2W.json"

namespace IOHC {
    /// Commands sent to 2W heaters (Atlantic, Sauter, Thermor...).
    enum class DeviceButton {
        powerOn,
        setTemp,
        setMode,
        setPresence,
        setWindow,
        midnight,
        associate,
    };

    class iohcCozyDevice2W : public iohcDevice {
    public:
        static iohcCozyDevice2W *getInstance();
        ~iohcCozyDevice2W() override = default;

        Memorize memorizeSend; //2W only

        address gateway{}; // board address (iohcDevice::gatewayAddress)

        // The frame comes from the board or is addressed to it.
        bool involvesGateway(const address nodeSrc, const address nodeDst) const;
        void cmd(DeviceButton cmd, Tokens *data);
        bool load();
        bool save();

        // Radiateurs connus (Cozy2W.json) : commandes new2W, del2W, list2W.
        bool addDevice(const address node, const std::string &name);
        bool removeDevice(const address node);
        void listDevices() const;
        bool isKnown(const address node) const;  // haven-io: in Cozy2W.json

        static void forgePacket(iohcPacket *packet, const std::vector<uint8_t> &vector);

    private:
        iohcCozyDevice2W();

        typedef std::array<uint8_t, 3> Address;
        std::vector<Address> targets(Tokens *data, size_t argIndex) const;
        void sendTo(const std::vector<Address> &to, uint8_t command, const std::vector<uint8_t> &toSend,
                    bool endFrame = false);

        struct device {
            address _node{};
            std::string _description;
        };

        std::vector<device> devices;
    };
}
#endif
