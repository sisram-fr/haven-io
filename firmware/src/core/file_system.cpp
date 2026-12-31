// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (audit, quality): generated comments shortened.
// Modified by sqidram (2026) for Haven-io (audit, architecture): silent fileExists() and removeFile(), messages through the log API.
// Modified by sqidram (2026) for Haven-io: assignment in a condition in parentheses (GCC 14).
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
#include "board_config.h"
#include "core/log_buffer.h"
#include <sys/stat.h>

// Prints one file of dirName (name and size), indented by level.
void printFileInfo(const char* dirName, const char* filePath, uint8_t level) {
  File file = LittleFS.open((String(dirName) + String(filePath)).c_str(), "r");
  if (!file.isDirectory()) {
    std::string depth((level), '\t');
    Serial.printf("%s", depth.c_str());
    Serial.print(filePath);
    Serial.print("\t\t");
    Serial.println(file.size());
  }
  file.close();
}

// Lists dirName and its sub-folders, indented by level.
void traverseDirectory(const char* dirName, uint8_t level) {

#if defined(ESP32)
  File root = LittleFS.open(dirName);
  File fileName;
  while ((fileName = root.openNextFile())) {
    if(fileName.isDirectory()){
      std::string depth((level), '\t');
      Serial.printf("%s", depth.c_str());
      Serial.printf("%s\n", fileName.name());
      traverseDirectory((String(dirName) + "/" + fileName).c_str(), level+1);
    } else {
      printFileInfo(dirName, fileName.name(), level);
    }
  }
#endif
}

void listFS() {
    traverseDirectory("/", 0);
}

// Prints the content of the file fname on the console.
void cat(const char *fname) {
    if (!fileExists(fname)) {
      logWarning("File %s does not exist", fname);
      return;
    }
    File file = LittleFS.open(fname, "r");
    String record = file.readString();
    Serial.printf("%s\n", record.c_str());
    file.close();
}

// Deletes the file fname, if it exists.
void rm(const char *fname) {
    if (!fileExists(fname)) {
      logWarning("File %s does not exist", fname);
      return;
    }
    removeFile(fname);
}

// LittleFS is mounted at /littlefs: stat() answers without printing anything.
bool fileExists(const char *path) {
    struct stat st;
    return ::stat((std::string("/littlefs") + path).c_str(), &st) == 0;
}

void removeFile(const char *path) {
    if (fileExists(path)) LittleFS.remove(path);
}
