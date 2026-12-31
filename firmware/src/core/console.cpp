// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): safe string copy (snprintf) in addHandler, old commented-out code removed.
// Modified by sqidram (2026) for Haven-io (audit, architecture): commands in a std::vector (no malloc, no char casts), any line ending accepted, empty arguments skipped.
// Modified by sqidram (2026) for Haven-io: atomic shared flags and serial buffer protected against overflow; scanMode takes the address to test.
// Modified by sqidram (2026) for Haven-io: 2W heaters managed by new2W/del2W/list2W, discovered devices (discovered);
//   target address as an argument of 2W commands; discover2A, init() and commented-out blocks removed.
// Modified by sqidram (2026) for Haven-io (audit): webPass command (optional web password).
// Modified by sqidram (2026) for Haven-io (audit): console in its own task (no longer in the esp_timer task); one entry point
//   for the console and the web (Cmd::execute), one command at a time; cat, rm and editRemote check their arguments.
// Modified by sqidram (2026) for Haven-io (audit): mqttUser / mqttPass without a value remove it (B7); mode4 variant (B4).
// Modified by sqidram (2026) for Haven-io: type1W and room1W commands (Home Assistant type and room of a blind); time1W takes an optional closing time; scans refused over the radio send time limit.
// Modified by sqidram (2026) for Haven-io (security note F5f): mode3 removed (it sent "open", not the light or up/down command of a real remote).
// Modified by sqidram (2026) for Haven-io: printf arguments cast to their format (GCC 14).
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
#include "radio/tx_airtime.h"
#include "core/file_system.h"
#include "devices/remote_1w.h"
#include "devices/cozy_2w.h"
#include "devices/other_2w.h"
#include "devices/remote_map.h"
#include "devices/system_table.h"
#include "protocol/iohc_packet.h"
#include "core/console.h"
#include "network/wifi_connection.h"
#include "display/oled.h"
#include "protocol/iohc_crypto.h"
#include <algorithm>
#include <cstdlib>
#if defined(MQTT)
#include "network/mqtt.h"
#endif
#include "core/nvs.h"
#include "core/log_buffer.h"
#if defined(WEBSERVER)
#include "network/web_server.h"
#endif

std::atomic<ConnState> mqttStatus{ConnState::Disconnected};



void tokenize(std::string const &str, const char delim, Tokens &out) {
  std::stringstream ss(str);
  std::string s;
  while (std::getline(ss, s, delim)) {
    if (!s.empty()) out.push_back(s);  // haven-io: "stop  ABCD" (two spaces) no longer gives an empty argument
  }
}


namespace Cmd {
std::atomic<bool> verbosity = true;   // haven-io: shared between tasks (commit 5067cc6)
std::atomic<bool> pairMode = false;
std::atomic<bool> scanMode = false;

static char _rxbuffer[512];
static uint16_t _len = 0;   // haven-io: uint8_t overflowed at 256 with a 512-byte buffer
static uint16_t _avail = 0;
/**
 * The function `createCommands()` initializes and adds various command handlers for controlling
 * different devices and functionalities.
 */
void createCommands() {
    // Atlantic 2W
    // 2W heaters: without an address, the command goes to all those in the list (new2W).
    Cmd::addHandler("powerOn", "Retrieve paired devices [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::powerOn, cmd);
    });
    Cmd::addHandler("setTemp", "7.0 to 28.0 - 0 get actual temp [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setTemp, cmd);
    });
    Cmd::addHandler("setMode", "auto prog manual off - FF to get actual mode [address]",
                    [](Tokens *cmd)-> void {
                        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setMode, cmd);
                    });
    Cmd::addHandler("setPresence", "on off [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setPresence, cmd);
    });
    Cmd::addHandler("setWindow", "open close [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setWindow, cmd);
    });
    Cmd::addHandler("midnight", "Synchro Paired [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::midnight, cmd);
    });
    Cmd::addHandler("associate", "Synchro Paired [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::associate, cmd);
    });
    Cmd::addHandler("new2W", "Add a 2W heater: new2W <address> <name>", [](Tokens *cmd)-> void {
        IOHC::address node{};
        if (cmd->size() < 3 || hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Usage: new2W <address> <name>");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) name += " " + cmd->at(i);
        IOHC::iohcCozyDevice2W::getInstance()->addDevice(node, name);
        logInfo("2W device saved: %s", cmd->at(1).c_str());
    });
    Cmd::addHandler("del2W", "Remove a 2W heater: del2W <address>", [](Tokens *cmd)-> void {
        IOHC::address node{};
        if (cmd->size() < 2 || hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Usage: del2W <address>");
            return;
        }
        if (IOHC::iohcCozyDevice2W::getInstance()->removeDevice(node)) logInfo("2W device removed");
        else logWarning("Unknown 2W device");
    });
    Cmd::addHandler("list2W", "List 2W heaters and the gateway address", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->listDevices();
    });
    Cmd::addHandler("custom", "Test unknown commands: custom <address>", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::custom, cmd);
    });
    Cmd::addHandler("custom60", "Test 0x60 commands: custom60 <address> <value>", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::custom60, cmd);
    });
    // 1W
    Cmd::addHandler("pair", "1W put device in pair mode", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Pair, cmd);
    });
    Cmd::addHandler("add", "1W add controller to device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Add, cmd);
    });
    Cmd::addHandler("remove", "1W remove controller from device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Remove, cmd);
    });
    Cmd::addHandler("open", "1W open device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Open, cmd);
    });
    Cmd::addHandler("close", "1W close device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Close, cmd);
    });
    Cmd::addHandler("stop", "1W stop device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Stop, cmd);
    });
    Cmd::addHandler("position", "1W set position 0-100", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Position, cmd);
    });
    Cmd::addHandler("absolute", "1W set absolute position 0-100", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Absolute, cmd);
    });
    Cmd::addHandler("vent", "1W vent device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Vent, cmd);
    });
    Cmd::addHandler("force", "1W force device open", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::ForceOpen, cmd);
    });
    Cmd::addHandler("mode1", "1W Mode1", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode1, cmd);
    });
    Cmd::addHandler("mode2", "1W Mode2", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode2, cmd);
    });
    Cmd::addHandler("mode4", "1W Mode4: mode4 <device> [2 = second variant]", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode4, cmd);
    });
    Cmd::addHandler("new1W", "Add new 1W device", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: new1W <name>");
            return;
        }
        std::string name = cmd->at(1);
        for (size_t i = 2; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemote1W::getInstance()->addRemote(name);
    });
    Cmd::addHandler("del1W", "Remove 1W device", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: del1W <description>");
            return;
        }
        IOHC::iohcRemote1W::getInstance()->removeRemote(cmd->at(1));
    });
    Cmd::addHandler("edit1W", "Edit 1W device name", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: edit1W <description> <name>");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemote1W::getInstance()->renameRemote(cmd->at(1), name);
    });
    Cmd::addHandler("time1W", "Set 1W device travel time: time1W <description> <opening s> [closing s]",
                    [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: time1W <description> <opening seconds> [closing seconds]");
            return;
        }
        const uint32_t up = strtoul(cmd->at(2).c_str(), nullptr, 10);
        const uint32_t down = cmd->size() > 3 ? strtoul(cmd->at(3).c_str(), nullptr, 10) : up;
        IOHC::iohcRemote1W::getInstance()->setTravelTime(cmd->at(1), up, down);
    });
    Cmd::addHandler("repeat1W", "Set 1W device retry on no response", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: repeat1W <description> <0|1>");
            return;
        }
        std::string value = cmd->at(2);
        std::transform(value.begin(), value.end(), value.begin(), ::tolower);
        bool enabled = value == "1" || value == "true" || value == "yes" || value == "on";
        IOHC::iohcRemote1W::getInstance()->setRepeatOnNoResponse(cmd->at(1), enabled);
    });
    Cmd::addHandler("type1W", "Home Assistant type of a 1W device: shutter, blind, shade, awning, curtain, window, garage, gate, door, damper",
                    [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: type1W <description> <type>");
            return;
        }
        IOHC::iohcRemote1W::getInstance()->setDeviceClass(cmd->at(1), cmd->at(2));
    });
    Cmd::addHandler("room1W", "Room of a 1W device for Home Assistant, empty = none: room1W <description> [room]",
                    [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: room1W <description> [room]");
            return;
        }
        std::string room;
        for (size_t i = 2; i < cmd->size(); ++i) {
            room += (i > 2 ? " " : "") + cmd->at(i);
        }
        IOHC::iohcRemote1W::getInstance()->setArea(cmd->at(1), room);
    });
    Cmd::addHandler("list1W", "List 1W devices", [](Tokens *cmd)-> void {
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        for (const auto &r : remotes) {
            Serial.printf("%s: %s %u/%u s %s repeatOnNoResponse=%s\n",
                          r.description.c_str(),
                          r.name.c_str(),
                          static_cast<unsigned>(r.travelTime), static_cast<unsigned>(r.travelTimeDown),
                          r.paired ? "paired" : "unpaired",
                          r.repeatOnNoResponse ? "true" : "false");
        }
    });
    // Remote map
    Cmd::addHandler("newRemote", "Create remote with address and name", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: newRemote <address> <name>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Invalid address");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemoteMap::getInstance()->add(node, name);
    });
    Cmd::addHandler("editRemote", "Edit remote name", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: editRemote <address> <name>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Invalid address");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemoteMap::getInstance()->renameDevice(node, name);
    });
    Cmd::addHandler("linkRemote", "Link device to remote", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: linkRemote <address> <device>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Invalid address");
            return;
        }
        IOHC::iohcRemoteMap::getInstance()->linkDevice(node, cmd->at(2));
    });
    Cmd::addHandler("unlinkRemote", "Remove device from remote", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            logWarning("Usage: unlinkRemote <address> <device>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Invalid address");
            return;
        }
        IOHC::iohcRemoteMap::getInstance()->unlinkDevice(node, cmd->at(2));
    });
    Cmd::addHandler("delRemote", "Remove remote", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: delRemote <address>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            logWarning("Invalid address");
            return;
        }
        IOHC::iohcRemoteMap::getInstance()->remove(node);
    });
    // Other 2W
    Cmd::addHandler("discovery", "Send discovery on air", [](Tokens *cmd)-> void {
        if (!IOHC::txAirtimeAllowsScan()) return;
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::discovery, nullptr);
    });
    Cmd::addHandler("discovered", "Show devices that answered a discovery", [](Tokens *cmd)-> void {
        IOHC::iohcSystemTable::getInstance()->dump();
    });
    Cmd::addHandler("getName", "Name of a device: getName <address>", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::getName, cmd);
    });
    // haven-io: the address to test is given by the user (before: hard-coded address of a device of the original author).
    Cmd::addHandler("scanMode", "Test which commands a 2W device accepts: scanMode <address>", [](Tokens *cmd)-> void {
        IOHC::address target{};
        if (cmd->size() < 2 || hexStringToBytes(cmd->at(1), target) != sizeof(IOHC::address)) {
            logWarning("Usage: scanMode <address> (6 hex digits, e.g. scanMode 1a2b3c)");
            return;
        }
        if (!IOHC::txAirtimeAllowsScan()) return;
        auto *other = IOHC::iohcOtherDevice2W::getInstance();
        memcpy(other->scanTarget, target, sizeof(IOHC::address));
        other->initializeValid();   // start from an empty result on every scan
        scanMode = true;
        logInfo("Scan of %s started, type scanDump to see the result", cmd->at(1).c_str());
        other->cmd(IOHC::Other2WButton::checkCmd, nullptr);
    });
    Cmd::addHandler("scanDump", "Dump Scan Results", [](Tokens *cmd)-> void {
        scanMode = false;
        IOHC::iohcOtherDevice2W::getInstance()->scanDump();
    });
    Cmd::addHandler("verbose", "Toggle verbose output on packets list",
                    [](Tokens *cmd)-> void { verbosity = !verbosity; });

    Cmd::addHandler("pairMode", "pairMode", [](Tokens *cmd)-> void { pairMode = !pairMode; });

    // Utils
    Cmd::addHandler("dump", "Dump Transceiver registers", [](Tokens *cmd)-> void {
        Radio::dump();
    });
    Cmd::addHandler("ls", "List filesystem", [](Tokens *cmd)-> void { listFS(); });
    // haven-io (audit E5): file name required (before: crash without it).
    Cmd::addHandler("cat", "Print file content: cat <file>", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) { logWarning("Usage: cat <file>"); return; }
        cat(cmd->at(1).c_str());
    });
    Cmd::addHandler("rm", "Remove file: rm <file>", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) { logWarning("Usage: rm <file>"); return; }
        rm(cmd->at(1).c_str());
    });
    Cmd::addHandler("lastAddr", "Show last received address", [](Tokens *cmd)-> void {
        const IOHC::Address3 addr = IOHC::lastFromAddress.load();
        logInfo("Last address: %s", bytesToHexString(addr.b, sizeof(addr.b)).c_str());
    });
#if defined(MQTT)
    // haven-io (audit E2): the settings go through setMqttSettings(); the MQTT task
    // reconnects by itself (before: the client was reconfigured from the console task).
    Cmd::addHandler("mqttIp", "Set MQTT server IP", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: mqttIp <ip>");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.server = cmd->at(1);
        setMqttSettings(s);
    });
    // haven-io (audit B7): without a value, mqttUser and mqttPass remove the user / password.
    Cmd::addHandler("mqttUser", "MQTT username, empty = none: mqttUser [user]", [](Tokens *cmd)-> void {
        MqttSettings s = getMqttSettings();
        s.user = cmd->size() > 1 ? cmd->at(1) : "";
        setMqttSettings(s);
    });
    Cmd::addHandler("mqttId", "Set MQTT client ID", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: mqttId <id>");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.clientId = cmd->at(1);
        setMqttSettings(s);
    });
    Cmd::addHandler("mqttPass", "MQTT password, empty = none: mqttPass [password]", [](Tokens *cmd)-> void {
        MqttSettings s = getMqttSettings();
        s.password = cmd->size() > 1 ? cmd->at(1) : "";
        setMqttSettings(s);
    });
    Cmd::addHandler("mqttPort", "Set MQTT port", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: mqttPort <port>");
            return;
        }
        int port = atoi(cmd->at(1).c_str());
        if (port <= 0 || port > 65535) {
            logWarning("Invalid port value");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.port = static_cast<uint16_t>(port);
        setMqttSettings(s);
    });
    Cmd::addHandler("mqttDiscovery", "Set MQTT discovery topic", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            logWarning("Usage: mqttDiscovery <topic>");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.discoveryTopic = cmd->at(1);
        setMqttSettings(s);
    });
#endif
    Cmd::addHandler("wifiClear", "Clear configured WiFi settings and restart device", [](Tokens *cmd)-> void {
        clearWifi();
    });
#if defined(WEBSERVER)
    // haven-io (audit C1): set or remove the web password, e.g. when it is forgotten (USB).
    Cmd::addHandler("webPass", "Web password, empty = none: webPass [password]", [](Tokens *cmd)-> void {
        const std::string password = cmd->size() > 1 ? cmd->at(1) : "";
        if (!setWebPassword(password)) {
            logWarning("Web password: %u to %u characters", static_cast<unsigned>(WEB_PASSWORD_MIN_LEN), static_cast<unsigned>(WEB_PASSWORD_MAX_LEN));
        }
    });
#endif
    Cmd::addHandler("discover28", "Send a 0x28 discovery to all 2W devices", [](Tokens *cmd)-> void {
        if (!IOHC::txAirtimeAllowsScan()) return;
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::discover28, nullptr);
    });
}

// haven-io (audit, architecture): the commands are kept in a vector of C++ strings.
// Before: a C array of 100 entries allocated with malloc, names cut at 14 characters.
struct Command {
  std::string name;
  std::string description;
  void (*handler)(Tokens *);
};
static std::vector<Command> s_commands;

bool addHandler(const char *name, const char *description, void (*handler)(Tokens *)) {
  if (!name || !handler) return false;
  for (const auto &c : s_commands) {
    if (c.name == name) return false;
  }
  s_commands.push_back({name, description ? description : "", handler});
  return true;
}

// Reads the USB console. A line ends with "\n", "\r\n" or "\r" (before: exactly
// two characters were cut, so "help\n" from a terminal sending only "\n" became "hel").
static char *cmdReceived(bool echo) {
  _avail = Serial.available();
  if (_avail) {
    // haven-io: never write past the buffer (keep 1 byte for the '\0')
    if ((_len + _avail) > sizeof(_rxbuffer) - 1) {
      _avail = sizeof(_rxbuffer) - 1 - _len;
      logWarning("Console: too much data, line cut at 511 bytes");
    }
    _len += Serial.readBytes(&_rxbuffer[_len], _avail);
    if (echo) {
      _rxbuffer[_len] = '\0';
      Serial.printf("%s", &_rxbuffer[_len - _avail]);
    }
  }
  if (_len == 0) return nullptr;
  const char last = _rxbuffer[_len - 1];
  if (last != '\n' && last != '\r') return nullptr;
  uint16_t end = _len;
  while (end > 0 && (_rxbuffer[end - 1] == '\n' || _rxbuffer[end - 1] == '\r')) --end;
  _rxbuffer[end] = '\0';
  _len = 0;
  return _rxbuffer;
}

// haven-io (audit E3): one entry point for every command (USB console and web
// interface), one command at a time. Commands touch shared objects (2W devices,
// files, radio) that are not made to be used by two tasks at once.
static SemaphoreHandle_t s_commandMutex = xSemaphoreCreateMutex();

bool execute(Tokens &segments) {
  if (segments.empty())
    return false;
  xSemaphoreTake(s_commandMutex, portMAX_DELAY);
  bool found = false;
  if (segments[0] == "help") {
    Serial.printf("\nRegistered commands:\n");
    for (const auto &c : s_commands) {
      Serial.printf("- %s\t%s\n", c.name.c_str(), c.description.c_str());
    }
    Serial.printf("- help\tThis command\n\n");
    found = true;
  } else {
    for (const auto &c : s_commands) {
      if (c.name == segments[0]) {
        c.handler(&segments);
        found = true;
        break;
      }
    }
  }
  xSemaphoreGive(s_commandMutex);
  return found;
}

static void cmdFuncHandler() {
  char *cmd = cmdReceived(true);
  if (!cmd || !strlen(cmd))
    return;

  Tokens segments;
  tokenize(cmd, ' ', segments);
  if (!execute(segments))
    logWarning("Unknown command: %s (type help)", segments.empty() ? "" : segments[0].c_str());
}

// haven-io (audit E3): the USB console has its own task. Before, it ran in the
// esp_timer task, so a long command (Wi-Fi scan, file listing) delayed every
// timer, including the one that sends radio frames.
static constexpr uint32_t CONSOLE_POLL_MS = 50;

static void consoleTask(void *) {
  while (true) {
    cmdFuncHandler();
    vTaskDelay(pdMS_TO_TICKS(CONSOLE_POLL_MS));
  }
}

void startConsole() {
  if (xTaskCreatePinnedToCore(consoleTask, "console", 8192, nullptr, 1, nullptr, tskNO_AFFINITY) != pdPASS) {
    logError("Failed to create the console task");
  }
}

}
