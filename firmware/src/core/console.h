// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: init(), consoleTimer, LOG macro and commented-out includes (never used) removed.
// Modified by sqidram (2026) for Haven-io (audit): console in its own task; Cmd::execute, one command at a time.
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

#ifndef INTERACT_H
#define INTERACT_H
/*
  MQTT & Command Line interaction
*/
#include "board_config.h"
#include "user_config.h"

#include <atomic>
#include <vector>
#include <sstream>
#include <cstring>
#include <algorithm>

extern "C" {
        #include "freertos/FreeRTOS.h"
        #include "freertos/timers.h"
}

#if defined(WEBSERVER)
#include "network/web_server.h"
#endif
#if defined(MQTT)
#include "network/mqtt.h"
#endif

#include "core/utils.h"
#include "core/tokens.h"

namespace IOHC {
  class iohcRemote1W;
}

#if defined(ESP32)
  #include "radio/ticker_us.h"
  #define MAXCMDS 100
#endif

enum class ConnState { Connecting, Connected, Disconnected };
extern std::atomic<ConnState> mqttStatus;  // haven-io (audit E2): written by the MQTT callbacks, read everywhere
void tokenize(std::string const &str, const char delim, Tokens &out);

struct _cmdEntry {
    char cmd[15];
    char description[61];
    void (*handler)(Tokens*);
};


namespace Cmd {

extern std::atomic<bool> verbosity;
extern std::atomic<bool> pairMode;
extern std::atomic<bool> scanMode;



bool addHandler(char *cmd, char *description, void (*handler)(Tokens*));
// Runs one command (name + arguments); false if unknown. Safe from any task.
bool execute(Tokens &segments);
// Starts the USB console task (reads the serial port, runs the commands).
void startConsole();
void createCommands();

}

#endif
