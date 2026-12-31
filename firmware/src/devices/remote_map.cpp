// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit): invalid RemoteMap.json addresses skipped at load.
// Modified by sqidram (2026) for Haven-io (audit, quality): size printed with %u.
// Modified by sqidram (2026) for Haven-io (audit, architecture): getInstance() with a local static, messages through the log API, silent file checks.
// Modified by sqidram (2026) for Haven-io: each remote is published to Home Assistant (added, renamed, removed, file restored).
// Modified by sqidram (2026) for Haven-io (security notes F5b, F5c): file written through writeFileSafely; an entry without a device list is skipped, and a file with only such entries is refused (a blind file restored here by mistake).
// Modified by sqidram (2026) for Haven-io: Home Assistant updates through network/mqtt.h only (no MQTT library here).
#include "devices/remote_map.h"
#include "core/safe_file.h"
#include "core/log_buffer.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include "core/file_system.h"
#include "protocol/iohc_crypto.h"
#include "devices/remote_1w.h"
#include <cstring>
#if defined(MQTT)
#include "network/mqtt.h"
#endif
#include <algorithm>

namespace IOHC {

    // haven-io: the remote as a Home Assistant device (event entity), when MQTT is connected.
    static void publishToHomeAssistant(const address node, const std::string &name) {
#if defined(MQTT)
        publishRemoteDiscovery(bytesToHexString(node, sizeof(address)), name);
#else
        (void) node;
        (void) name;
#endif
    }

    static std::string resolveDevice(const std::string &device) {
        const auto &remotes = iohcRemote1W::getInstance()->getRemotes();
        for (const auto &r : remotes) {
            std::string id = bytesToHexString(r.node, sizeof(r.node));
            if (device == id || device == r.description) {
                return r.description;
            }
        }
        return device;
    }

    // haven-io (audit, architecture): created once, on the first call, even when two tasks ask at
    // the same time (C++ local static). Before: "if (!p) p = new ..." could create two of them.
    iohcRemoteMap* iohcRemoteMap::getInstance() {
        static iohcRemoteMap *const instance = [] {
            auto *created = new iohcRemoteMap();
            created->load();
            return created;
        }();
        return instance;
    }

    iohcRemoteMap::iohcRemoteMap() = default;

    bool iohcRemoteMap::load() {
        _entries.clear();
        if (!fileExists(REMOTE_MAP_FILE)) {
            logWarning("Remote map file not available");
            return false;
        }
        fs::File f = LittleFS.open(REMOTE_MAP_FILE, "r");
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, f);
        f.close();
        if (error) {
            logError("%s: failed to parse JSON: %s", REMOTE_MAP_FILE, error.c_str());
            return false;
        }
        for (JsonPair kv : doc.as<JsonObject>()) {
            entry e{};
            JsonObject obj = kv.value().as<JsonObject>();
            if (hexStringToBytes(kv.key().c_str(), e.node) != sizeof(e.node) || !obj["devices"].is<JsonArray>()) {
                logWarning("RemoteMap.json: invalid entry skipped: %s", kv.key().c_str());
                continue;
            }
            e.name = obj["name"].as<std::string>();
            JsonArray jarr = obj["devices"].as<JsonArray>();
            for (auto v : jarr) {
                e.devices.push_back(resolveDevice(v.as<std::string>()));
            }
            _entries.push_back(e);
            publishToHomeAssistant(e.node, e.name);  // after a restored backup (at start-up: not connected yet)
        }
        logInfo("Loaded %u remotes map", static_cast<unsigned>(_entries.size()));
        // A file with entries but none valid is not a remote map (a blind file restored here).
        return !_entries.empty() || doc.as<JsonObject>().size() == 0;
    }

    const iohcRemoteMap::entry* iohcRemoteMap::find(const address node) const {
        for (const auto &e : _entries) {
            if (memcmp(e.node, node, sizeof(address)) == 0)
                return &e;
        }
        return nullptr;
    }

    const std::vector<iohcRemoteMap::entry>& iohcRemoteMap::getEntries() const {
        return _entries;
    }

    bool iohcRemoteMap::save() {
        JsonDocument doc;
        for (const auto &e : _entries) {
            auto jobj = doc[bytesToHexString(e.node, sizeof(e.node))].to<JsonObject>();
            jobj["name"] = e.name;
            auto jarr = jobj["devices"].to<JsonArray>();
            for (const auto &d : e.devices) {
                jarr.add(d);
            }
        }
        std::string content;
        serializeJson(doc, content);
        return writeFileSafely(REMOTE_MAP_FILE, content);
    }

    bool iohcRemoteMap::add(const address node, const std::string &name) {
        if (find(node)) {
            logWarning("Remote already exists");
            return false;
        }
        entry e{};
        memcpy(e.node, node, sizeof(address));
        e.name = name;
        _entries.push_back(e);
        publishToHomeAssistant(e.node, e.name);
        return save();
    }

    bool iohcRemoteMap::linkDevice(const address node, const std::string &device) {
        std::string desc = resolveDevice(device);
        for (auto &e : _entries) {
            if (memcmp(e.node, node, sizeof(address)) == 0) {
                if (std::find(e.devices.begin(), e.devices.end(), desc) == e.devices.end()) {
                    e.devices.push_back(desc);
                    return save();
                }
                logWarning("Device already linked");
                return false;
            }
        }
        logWarning("Remote not found");
        return false;
    }

    bool iohcRemoteMap::unlinkDevice(const address node, const std::string &device) {
        std::string desc = resolveDevice(device);
        for (auto &e : _entries) {
            if (memcmp(e.node, node, sizeof(address)) == 0) {
                auto it = std::find(e.devices.begin(), e.devices.end(), desc);
                if (it != e.devices.end()) {
                    e.devices.erase(it);
                    return save();
                }
                logWarning("Device not found");
                return false;
            }
        }
        logWarning("Remote not found");
        return false;
    }

    bool iohcRemoteMap::renameDevice(const address node, const std::string &name) {
        auto it = std::find_if(_entries.begin(), _entries.end(),
                               [&](const entry &e) { return memcmp(e.node, node, sizeof(address)) == 0; });
        if (it == _entries.end()) {
            logWarning("Remote not found");
            return false;
        }
        it->name = name;
        publishToHomeAssistant(it->node, it->name);
        return save();
    }

    bool iohcRemoteMap::remove(const address node) {
        auto it = std::find_if(_entries.begin(), _entries.end(),
                               [&](const entry &e) { return memcmp(e.node, node, sizeof(address)) == 0; });
        if (it == _entries.end()) {
            logWarning("Remote not found");
            return false;
        }
#if defined(MQTT)
        removeRemoteDiscovery(bytesToHexString(node, sizeof(address)));
#endif
        _entries.erase(it);
        return save();
    }
}
