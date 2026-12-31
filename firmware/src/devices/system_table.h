// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: discovered devices shown in the Log (discovered command); file rewritten instead of appended to (broken JSON); never-used functions removed.
// Modified by sqidram (2026) for Haven-io (audit, architecture): singleton pointer removed (local static).
// Modified by sqidram (2026) for Haven-io: table behind a lock, copy for Home Assistant (entries).
// Modified by sqidram (2026) for Haven-io (security note S4): answers accepted only after a discovery started on the board, table bounded, file saved only when it changes and without loss on a power cut.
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

#ifndef IOHC_SYSTEMTABLE_H
#define IOHC_SYSTEMTABLE_H

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "devices/iohc_object.h"

#define IOHC_SYS_TABLE  "/sysTable.json"

/*
    Table of the devices that answered a radio discovery (0x2B frame),
    kept in /sysTable.json. Use the "discovered" command to show it.
*/
namespace IOHC {
    class iohcSystemTable {
        public:
            using Objects = std::map<std::string, iohcObject *>;

            static iohcSystemTable *getInstance();
            virtual ~iohcSystemTable();

            // haven-io (security note S4): anyone with an 868 MHz transmitter can send answers.
            // They are kept only for a while after a discovery started here, and the table is bounded.
            static constexpr size_t MAX_OBJECTS = 32;
            static constexpr uint32_t ANSWER_WINDOW_MS = 120000;  // discovery (~64 s on air) + answers
            void openDiscovery(uint32_t nowMs);
            bool acceptsAnswers(uint32_t nowMs) const;

            // True when the device is new. A full table or an unchanged answer writes nothing.
            bool addObject(address node, address backbone, uint8_t actuator[2], uint8_t manufacturer, uint8_t flags);
            void dump() const;   // to the Log
            // haven-io: copy of the table, (address, readable line) pairs, for Home Assistant.
            std::vector<std::pair<std::string, std::string>> entries() const;

        private:
            iohcSystemTable();
            bool load();
            bool save();
            void clear();

            Objects _objects;
            bool _discoveryOpen = false;
            uint32_t _discoveryStartMs = 0;
            // haven-io: the radio task adds, the MQTT task and the console read.
            mutable std::recursive_mutex _mutex;
    };
}
#endif
