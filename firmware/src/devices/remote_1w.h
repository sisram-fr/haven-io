// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): old commented-out code removed.
// Modified by sqidram (2026) for Haven-io (audit): getRemotes() returns a copy taken under the lock.
// Modified by sqidram (2026) for Haven-io (audit): restoreFrom (B6).
// Modified by sqidram (2026) for Haven-io (audit, quality): descriptionOf().
// Modified by sqidram (2026) for Haven-io (audit, architecture): singleton pointer removed (local static).
// Modified by sqidram (2026) for Haven-io: cover class and room of each blind (Home Assistant); separate closing time.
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

#ifndef IOHC_1W_DEVICE_H
#define IOHC_1W_DEVICE_H

#include "devices/iohc_device.h"
#include <vector>
#include <string>
#include "core/tokens.h"
#include "devices/blind_position.h"
#include "user_config.h"

#define IOHC_1W_REMOTE  "/1W.json"

/*
    Singleton class with a full implementation of a VELUX KLIxxx controller
    The type of the controller can be managed changing related value within its profile file (1W.json)
    Type can be multiple, as it would be for KLI310, KLI312 and KLI313
    Also, the address and private key can be configured within the same json file.
*/
namespace IOHC {
    enum class RemoteButton {
        Pair,
        Add,
        Remove,
        Open,
        Close,
        Stop,
        Vent,
        ForceOpen,
        Position,
        Absolute,
        Mode1, Mode2, Mode3, Mode4
    };

    class iohcRemote1W : public iohcDevice {
    public:
        struct remote {
            address node{};
            uint16_t sequence{};
            uint8_t key[16]{};
            std::vector<uint8_t> type{};
            uint8_t manufacturer{};
            bool paired{false};
            std::string description;
            std::string name;
            uint32_t travelTime{};      // seconds to fully open
            uint32_t travelTimeDown{};  // haven-io: seconds to fully close (1W.json "travel_time_down")
            bool repeatOnNoResponse{false};
            BlindPosition positionTracker{};
            enum class Movement { Idle, Opening, Closing } movement{Movement::Idle};
            float lastPublishedPosition{0.0f};
            float lastSavedPosition{0.0f};
            std::string lastPublishedState{};
            float targetPosition{-1.0f};
            // haven-io: what the blind is, for Home Assistant (icon, voice commands) and its room
            // (suggested_area, used when Home Assistant creates the device). Set in the web interface.
            std::string deviceClass{DEFAULT_COVER_CLASS};
            std::string area;
        };

        // The Home Assistant cover classes a blind can have.
        static bool isCoverClass(const std::string &deviceClass);

        static iohcRemote1W* getInstance();
        ~iohcRemote1W() override = default;

        void cmd(RemoteButton cmd, Tokens* data);
        void handleRemoteAction(RemoteButton cmd, const std::string &description);
        bool load();
        bool save();
        bool restoreFrom(const char *uploadedFile);  // haven-io (audit B6): replaces 1W.json, then reloads

        static void forgePacket(iohcPacket* packet, uint16_t typn);

        std::vector<remote> getRemotes() const;  // haven-io (audit E1): copy taken under the lock
        std::string descriptionOf(const std::string &id) const;  // blind with this address, "" if none
        bool addRemote(const std::string &name);
        bool removeRemote(const std::string &description);
        bool renameRemote(const std::string &description, const std::string &name);
        bool setTravelTime(const std::string &description, uint32_t travelTime, uint32_t travelTimeDown);
        bool setRepeatOnNoResponse(const std::string &description, bool repeatOnNoResponse);
        bool setDeviceClass(const std::string &description, const std::string &deviceClass);
        bool setArea(const std::string &description, const std::string &area);
        void updatePositions();

    private:
        iohcRemote1W();
        static void publishToHomeAssistant(const remote &r);  // discovery of all its entities, if MQTT is connected


    protected:
        int8_t target[3];


        std::vector<remote> remotes;
    };
}
#endif
