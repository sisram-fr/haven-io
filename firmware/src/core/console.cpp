// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): safe string copy (snprintf) in addHandler, old commented-out code removed.
// Modified by sqidram (2026) for Haven-io: atomic shared flags and serial buffer protected against overflow; scanMode takes the address to test.
// Modified by sqidram (2026) for Haven-io: 2W heaters managed by new2W/del2W/list2W, discovered devices (discovered);
//   target address as an argument of 2W commands; discover2A, init() and commented-out blocks removed.
// Modified by sqidram (2026) for Haven-io (audit): webPass command (optional web password).
// Modified by sqidram (2026) for Haven-io (audit): console in its own task (no longer in the esp_timer task); one entry point
//   for the console and the web (Cmd::execute), one command at a time; cat, rm and editRemote check their arguments.
// Modified by sqidram (2026) for Haven-io (audit): mqttUser / mqttPass without a value remove it (B7); mode4 variant (B4).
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

static _cmdEntry* _cmdHandler[MAXCMDS];
static uint8_t lastEntry = 0;


void tokenize(std::string const &str, const char delim, Tokens &out) {
  std::stringstream ss(str);
  std::string s;
  while (std::getline(ss, s, delim)) {
    out.push_back(s);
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
    Cmd::addHandler((char *) "powerOn", (char *) "Retrieve paired devices [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::powerOn, cmd);
    });
    Cmd::addHandler((char *) "setTemp", (char *) "7.0 to 28.0 - 0 get actual temp [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setTemp, cmd);
    });
    Cmd::addHandler((char *) "setMode", (char *) "auto prog manual off - FF to get actual mode [address]",
                    [](Tokens *cmd)-> void {
                        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setMode, cmd);
                    });
    Cmd::addHandler((char *) "setPresence", (char *) "on off [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setPresence, cmd);
    });
    Cmd::addHandler((char *) "setWindow", (char *) "open close [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::setWindow, cmd);
    });
    Cmd::addHandler((char *) "midnight", (char *) "Synchro Paired [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::midnight, cmd);
    });
    Cmd::addHandler((char *) "associate", (char *) "Synchro Paired [address]", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->cmd(IOHC::DeviceButton::associate, cmd);
    });
    Cmd::addHandler((char *) "new2W", (char *) "Add a 2W heater: new2W <address> <name>", [](Tokens *cmd)-> void {
        IOHC::address node{};
        if (cmd->size() < 3 || hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            addLogMessage("Usage: new2W <address> <name>");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) name += " " + cmd->at(i);
        IOHC::iohcCozyDevice2W::getInstance()->addDevice(node, name);
        addLogMessage(String("2W device saved: ") + cmd->at(1).c_str());
    });
    Cmd::addHandler((char *) "del2W", (char *) "Remove a 2W heater: del2W <address>", [](Tokens *cmd)-> void {
        IOHC::address node{};
        if (cmd->size() < 2 || hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            addLogMessage("Usage: del2W <address>");
            return;
        }
        addLogMessage(IOHC::iohcCozyDevice2W::getInstance()->removeDevice(node) ? "2W device removed" : "Unknown 2W device");
    });
    Cmd::addHandler((char *) "list2W", (char *) "List 2W heaters and the gateway address", [](Tokens *cmd)-> void {
        IOHC::iohcCozyDevice2W::getInstance()->listDevices();
    });
    Cmd::addHandler((char *) "custom", (char *) "Test unknown commands: custom <address>", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::custom, cmd);
    });
    Cmd::addHandler((char *) "custom60", (char *) "Test 0x60 commands: custom60 <address> <value>", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::custom60, cmd);
    });
    // 1W
    Cmd::addHandler((char *) "pair", (char *) "1W put device in pair mode", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Pair, cmd);
    });
    Cmd::addHandler((char *) "add", (char *) "1W add controller to device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Add, cmd);
    });
    Cmd::addHandler((char *) "remove", (char *) "1W remove controller from device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Remove, cmd);
    });
    Cmd::addHandler((char *) "open", (char *) "1W open device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Open, cmd);
    });
    Cmd::addHandler((char *) "close", (char *) "1W close device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Close, cmd);
    });
    Cmd::addHandler((char *) "stop", (char *) "1W stop device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Stop, cmd);
    });
    Cmd::addHandler((char *) "position", (char *) "1W set position 0-100", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Position, cmd);
    });
    Cmd::addHandler((char *) "absolute", (char *) "1W set absolute position 0-100", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Absolute, cmd);
    });
    Cmd::addHandler((char *) "vent", (char *) "1W vent device", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Vent, cmd);
    });
    Cmd::addHandler((char *) "force", (char *) "1W force device open", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::ForceOpen, cmd);
    });
    Cmd::addHandler((char *) "mode1", (char *) "1W Mode1", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode1, cmd);
    });
    Cmd::addHandler((char *) "mode2", (char *) "1W Mode2", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode2, cmd);
    });
    Cmd::addHandler((char *) "mode3", (char *) "1W Mode3", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode3, cmd);
    });
    Cmd::addHandler((char *) "mode4", (char *) "1W Mode4: mode4 <device> [2 = second variant]", [](Tokens *cmd)-> void {
        IOHC::iohcRemote1W::getInstance()->cmd(IOHC::RemoteButton::Mode4, cmd);
    });
    Cmd::addHandler((char *) "new1W", (char *) "Add new 1W device", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: new1W <name>");
            return;
        }
        std::string name = cmd->at(1);
        for (size_t i = 2; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemote1W::getInstance()->addRemote(name);
    });
    Cmd::addHandler((char *) "del1W", (char *) "Remove 1W device", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: del1W <description>");
            return;
        }
        IOHC::iohcRemote1W::getInstance()->removeRemote(cmd->at(1));
    });
    Cmd::addHandler((char *) "edit1W", (char *) "Edit 1W device name", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: edit1W <description> <name>");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemote1W::getInstance()->renameRemote(cmd->at(1), name);
    });
    Cmd::addHandler((char *) "time1W", (char *) "Set 1W device travel time", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: time1W <description> <seconds>");
            return;
        }
        uint32_t t = strtoul(cmd->at(2).c_str(), nullptr, 10);
        IOHC::iohcRemote1W::getInstance()->setTravelTime(cmd->at(1), t);
    });
    Cmd::addHandler((char *) "repeat1W", (char *) "Set 1W device retry on no response", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: repeat1W <description> <0|1>");
            return;
        }
        std::string value = cmd->at(2);
        std::transform(value.begin(), value.end(), value.begin(), ::tolower);
        bool enabled = value == "1" || value == "true" || value == "yes" || value == "on";
        IOHC::iohcRemote1W::getInstance()->setRepeatOnNoResponse(cmd->at(1), enabled);
    });
    Cmd::addHandler((char *) "list1W", (char *) "List 1W devices", [](Tokens *cmd)-> void {
        const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
        for (const auto &r : remotes) {
            Serial.printf("%s: %s %u %s repeatOnNoResponse=%s\n",
                          r.description.c_str(),
                          r.name.c_str(),
                          r.travelTime,
                          r.paired ? "paired" : "unpaired",
                          r.repeatOnNoResponse ? "true" : "false");
        }
    });
    // Remote map
    Cmd::addHandler((char *) "newRemote", (char *) "Create remote with address and name", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: newRemote <address> <name>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            Serial.println("Invalid address");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemoteMap::getInstance()->add(node, name);
    });
    Cmd::addHandler((char *) "editRemote", (char *) "Edit remote name", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: editRemote <address> <name>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            Serial.println("Invalid address");
            return;
        }
        std::string name = cmd->at(2);
        for (size_t i = 3; i < cmd->size(); ++i) {
            name += " " + cmd->at(i);
        }
        IOHC::iohcRemoteMap::getInstance()->renameDevice(node, name);
    });
    Cmd::addHandler((char *) "linkRemote", (char *) "Link device to remote", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: linkRemote <address> <device>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            Serial.println("Invalid address");
            return;
        }
        IOHC::iohcRemoteMap::getInstance()->linkDevice(node, cmd->at(2));
    });
    Cmd::addHandler((char *) "unlinkRemote", (char *) "Remove device from remote", [](Tokens *cmd)-> void {
        if (cmd->size() < 3) {
            Serial.println("Usage: unlinkRemote <address> <device>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            Serial.println("Invalid address");
            return;
        }
        IOHC::iohcRemoteMap::getInstance()->unlinkDevice(node, cmd->at(2));
    });
    Cmd::addHandler((char *) "delRemote", (char *) "Remove remote", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: delRemote <address>");
            return;
        }
        IOHC::address node{};
        if (hexStringToBytes(cmd->at(1), node) != sizeof(IOHC::address)) {
            Serial.println("Invalid address");
            return;
        }
        IOHC::iohcRemoteMap::getInstance()->remove(node);
    });
    // Other 2W
    Cmd::addHandler((char *) "discovery", (char *) "Send discovery on air", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::discovery, nullptr);
    });
    Cmd::addHandler((char *) "discovered", (char *) "Show devices that answered a discovery", [](Tokens *cmd)-> void {
        IOHC::iohcSystemTable::getInstance()->dump();
    });
    Cmd::addHandler((char *) "getName", (char *) "Name of a device: getName <address>", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::getName, cmd);
    });
    // haven-io: the address to test is given by the user (before: hard-coded address of a device of the original author).
    Cmd::addHandler((char *) "scanMode", (char *) "Test which commands a 2W device accepts: scanMode <address>", [](Tokens *cmd)-> void {
        IOHC::address target{};
        if (cmd->size() < 2 || hexStringToBytes(cmd->at(1), target) != sizeof(IOHC::address)) {
            addLogMessage("Usage: scanMode <address> (6 hex digits, e.g. scanMode 1a2b3c)");
            return;
        }
        auto *other = IOHC::iohcOtherDevice2W::getInstance();
        memcpy(other->scanTarget, target, sizeof(IOHC::address));
        other->initializeValid();   // start from an empty result on every scan
        scanMode = true;
        addLogMessage(String("Scan of ") + cmd->at(1).c_str() + " started, type scanDump to see the result");
        other->cmd(IOHC::Other2WButton::checkCmd, nullptr);
    });
    Cmd::addHandler((char *) "scanDump", (char *) "Dump Scan Results", [](Tokens *cmd)-> void {
        scanMode = false;
        IOHC::iohcOtherDevice2W::getInstance()->scanDump();
    });
    Cmd::addHandler((char *) "verbose", (char *) "Toggle verbose output on packets list",
                    [](Tokens *cmd)-> void { verbosity = !verbosity; });

    Cmd::addHandler((char *) "pairMode", (char *) "pairMode", [](Tokens *cmd)-> void { pairMode = !pairMode; });

    // Utils
    Cmd::addHandler((char *) "dump", (char *) "Dump Transceiver registers", [](Tokens *cmd)-> void {
        Radio::dump();
    });
    Cmd::addHandler((char *) "ls", (char *) "List filesystem", [](Tokens *cmd)-> void { listFS(); });
    // haven-io (audit E5): file name required (before: crash without it).
    Cmd::addHandler((char *) "cat", (char *) "Print file content: cat <file>", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) { Serial.println("Usage: cat <file>"); return; }
        cat(cmd->at(1).c_str());
    });
    Cmd::addHandler((char *) "rm", (char *) "Remove file: rm <file>", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) { Serial.println("Usage: rm <file>"); return; }
        rm(cmd->at(1).c_str());
    });
    Cmd::addHandler((char *) "lastAddr", (char *) "Show last received address", [](Tokens *cmd)-> void {
        const IOHC::Address3 addr = IOHC::lastFromAddress.load();
        Serial.println(bytesToHexString(addr.b, sizeof(addr.b)).c_str());
    });
#if defined(MQTT)
    // haven-io (audit E2): the settings go through setMqttSettings(); the MQTT task
    // reconnects by itself (before: the client was reconfigured from the console task).
    Cmd::addHandler((char *) "mqttIp", (char *) "Set MQTT server IP", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: mqttIp <ip>");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.server = cmd->at(1);
        setMqttSettings(s);
    });
    // haven-io (audit B7): without a value, mqttUser and mqttPass remove the user / password.
    Cmd::addHandler((char *) "mqttUser", (char *) "MQTT username, empty = none: mqttUser [user]", [](Tokens *cmd)-> void {
        MqttSettings s = getMqttSettings();
        s.user = cmd->size() > 1 ? cmd->at(1) : "";
        setMqttSettings(s);
    });
    Cmd::addHandler((char *) "mqttId", (char *) "Set MQTT client ID", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: mqttId <id>");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.clientId = cmd->at(1);
        setMqttSettings(s);
    });
    Cmd::addHandler((char *) "mqttPass", (char *) "MQTT password, empty = none: mqttPass [password]", [](Tokens *cmd)-> void {
        MqttSettings s = getMqttSettings();
        s.password = cmd->size() > 1 ? cmd->at(1) : "";
        setMqttSettings(s);
    });
    Cmd::addHandler((char *) "mqttPort", (char *) "Set MQTT port", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: mqttPort <port>");
            return;
        }
        int port = atoi(cmd->at(1).c_str());
        if (port <= 0 || port > 65535) {
            Serial.println("Invalid port value");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.port = static_cast<uint16_t>(port);
        setMqttSettings(s);
    });
    Cmd::addHandler((char *) "mqttDiscovery", (char *) "Set MQTT discovery topic", [](Tokens *cmd)-> void {
        if (cmd->size() < 2) {
            Serial.println("Usage: mqttDiscovery <topic>");
            return;
        }
        MqttSettings s = getMqttSettings();
        s.discoveryTopic = cmd->at(1);
        setMqttSettings(s);
    });
#endif
    Cmd::addHandler((char *) "wifiClear", (char *) "Clear configured WiFi settings and restart device", [](Tokens *cmd)-> void {
        clearWifi();
    });
#if defined(WEBSERVER)
    // haven-io (audit C1): set or remove the web password, e.g. when it is forgotten (USB).
    Cmd::addHandler((char *) "webPass", (char *) "Web password, empty = none: webPass [password]", [](Tokens *cmd)-> void {
        const std::string password = cmd->size() > 1 ? cmd->at(1) : "";
        if (!setWebPassword(password)) {
            Serial.printf("Web password: %u to %u characters\n", static_cast<unsigned>(WEB_PASSWORD_MIN_LEN), static_cast<unsigned>(WEB_PASSWORD_MAX_LEN));
        }
    });
#endif
    Cmd::addHandler((char *) "discover28", (char *) "Send a 0x28 discovery to all 2W devices", [](Tokens *cmd)-> void {
        IOHC::iohcOtherDevice2W::getInstance()->cmd(IOHC::Other2WButton::discover28, nullptr);
    });
}

bool addHandler(char *cmd, char *description, void (*handler)(Tokens*)) {
  for (uint8_t idx = 0; idx < MAXCMDS; ++idx) {
    if (_cmdHandler[idx] != nullptr) {
    } else {
      void *alloc = malloc(sizeof(struct _cmdEntry));
      if (!alloc)
        return false;

      _cmdHandler[idx] = static_cast<_cmdEntry *>(alloc);
      memset(alloc, 0, sizeof(struct _cmdEntry));
      // haven-io: bounded copy, always ended by '\0'. Before, the length of the
      // description was compared to that of the command name (possible overflow).
      snprintf(_cmdHandler[idx]->cmd, sizeof(_cmdHandler[idx]->cmd), "%s", cmd);
      snprintf(_cmdHandler[idx]->description, sizeof(_cmdHandler[idx]->description), "%s", description);
      _cmdHandler[idx]->handler = handler;

      if (idx > lastEntry)
        lastEntry = idx;
      return true;
    }
  }
  return false;
}

static char *cmdReceived(bool echo) {
  _avail = Serial.available();
  if (_avail) {
    // haven-io: never write past the buffer (keep 1 byte for the '\0')
    if ((_len + _avail) > sizeof(_rxbuffer) - 1) {
      _avail = sizeof(_rxbuffer) - 1 - _len;
      Serial.println("Too much data, truncating it at 511 bytes");
    }
    _len += Serial.readBytes(&_rxbuffer[_len], _avail);
    if (echo) {
      _rxbuffer[_len] = '\0';
      Serial.printf("%s", &_rxbuffer[_len - _avail]);
    }
  }
  if (_len >= 2 && _rxbuffer[_len - 1] == 0x0a) {
    _rxbuffer[_len - 2] = '\0';
    _len = 0;
    return _rxbuffer;
  }
  return nullptr;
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
    for (uint8_t idx = 0; idx <= lastEntry; ++idx) {
      if (_cmdHandler[idx] == nullptr)
        continue;
      Serial.printf("- %s\t%s\n", _cmdHandler[idx]->cmd, _cmdHandler[idx]->description);
    }
    Serial.printf("- %s\t%s\n\n", (char *)"help", (char *)"This command");
    found = true;
  } else {
    for (uint8_t idx = 0; idx <= lastEntry; ++idx) {
      if (_cmdHandler[idx] != nullptr && strcmp(_cmdHandler[idx]->cmd, segments[0].c_str()) == 0) {
        _cmdHandler[idx]->handler(&segments);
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
    Serial.printf("*> Unknown <*\n");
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
    Serial.println("Failed to create the console task");
  }
}

}
