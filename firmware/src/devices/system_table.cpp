// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: JSON read errors checked.
// Modified by sqidram (2026) for Haven-io: discovered devices shown in the Log (discovered command); file rewritten instead of appended to (broken JSON); never-used functions removed.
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

#include "devices/system_table.h"
#include "core/log_buffer.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

namespace IOHC {
    iohcSystemTable *iohcSystemTable::_iohcSystemTable = nullptr;

    iohcSystemTable::iohcSystemTable() { this->load(); }

    iohcSystemTable *iohcSystemTable::getInstance() {
        if (!_iohcSystemTable)
            _iohcSystemTable = new iohcSystemTable();
        return _iohcSystemTable;
    }

    bool iohcSystemTable::addObject(address node, address backbone, uint8_t actuator[2], uint8_t manufacturer, uint8_t flags) {
        const std::string key = bytesToHexString(node, 3);
        auto *obj = new iohcObject(node, backbone, actuator, manufacturer, flags);
        auto it = _objects.find(key);
        const bool inserted = it == _objects.end();
        if (!inserted) delete it->second;   // before: the old object was never freed
        _objects[key] = obj;
        addLogMessage(String("Discovered: ") + obj->describe().c_str());
        this->save();
        return inserted;
    }

    void iohcSystemTable::clear() {
        for (auto &kv : _objects)
            delete kv.second;
        _objects.clear();
    }

    iohcSystemTable::~iohcSystemTable() {
        clear();
        if (_iohcSystemTable == this) _iohcSystemTable = nullptr;
    }

    bool iohcSystemTable::load()  {
        if (!LittleFS.exists(IOHC_SYS_TABLE)) {
            Serial.printf("*systable objects not available\n");
            return false;
        }
        Serial.printf("Loading systable objects from %s\n", IOHC_SYS_TABLE);

        fs::File f = LittleFS.open(IOHC_SYS_TABLE, "r", true);
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, f);
        f.close();

        // haven-io: do not go on with a damaged file (from djbenbe, commit caf99c7)
        if (error) {
            Serial.print("Failed to parse JSON: ");
            Serial.println(error.c_str());
            return false;
        }

        // { "aabbcc": { "values": "<object in hex>" }, ... }
        for (JsonPair kv : doc.as<JsonObject>()) {
            const char *values = kv.value()["values"] | "";
            if (!*values) continue;
            _objects[kv.key().c_str()] = new iohcObject(std::string(values));
        }
        return true;
    }

    bool iohcSystemTable::save()  {
        // haven-io: "w" (replace); before, "a+" appended a 2nd JSON object and broke the file.
        fs::File f = LittleFS.open(IOHC_SYS_TABLE, "w");
        if (!f) return false;
        JsonDocument doc;
        for (const auto &[key, obj] : _objects)
            doc[key]["values"] = obj->serialize();
        serializeJson(doc, f);
        f.close();
        return true;
    }

    void iohcSystemTable::dump() const {
        if (_objects.empty()) {
            addLogMessage("No device discovered yet (only 2W devices answer a discovery)");
            return;
        }
        for (const auto &kv : _objects)
            addLogMessage(String(kv.second->describe().c_str()));
    }
}
