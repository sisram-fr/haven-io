// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io (cleanup): a single restart function (scheduleRestart), fork names taken from user_config.h; setup portal filter (setupPortalGuard); compressed Preact interface (.gz, /a/ folder).
// Modified by sqidram (2026) for Haven-io: renaming, removal of the original project's services and stability fixes.
// Modified by sqidram (2026) for Haven-io (audit): CSRF header, local host names only, same-origin /ws, optional web password (Digest); MQTT password no longer sent back.
// Modified by sqidram (2026) for Haven-io: web password chosen on the setup page (required while none is set), 8 characters minimum.
// Modified by sqidram (2026) for Haven-io (audit): commands through Cmd::execute; MQTT settings through getMqttSettings/setMqttSettings.
// Modified by sqidram (2026) for Haven-io (audit): backup restore checked before replacing the file (B6); MQTT user and password can be removed (B7).
// Modified by sqidram (2026) for Haven-io (audit, quality): descriptionOf(), fallback defaults from user_config.h, commented-out include removed.
// Modified by sqidram (2026) for Haven-io (audit, architecture): log level sent to the page, messages through the log API, silent file checks.
// Modified by sqidram (2026) for Haven-io: main page opened by its .gz name (no false file system error).
// Modified by sqidram (2026) for Haven-io: blind type, room and closing time in /api/devices; real time of the log messages.
// Modified by sqidram (2026) for Haven-io: JSON handlers no longer replace an error answer with an empty 200.
// Modified by sqidram (2026) for Haven-io: guest page (/guest.html, /api/guest/*), open only from the home network; paths with ".." refused.
// Modified by sqidram (2026) for Haven-io: power saving on battery (/api/power).
// Modified by sqidram (2026) for Haven-io (audit): free memory in /api/info (heapFree, heapMinFree, heapLargestBlock).
// Modified by sqidram (2026) for Haven-io (audit): Wi-Fi scan in the background, web password under a lock, one backup upload at a time.
// Modified by sqidram (2026) for Haven-io: /api/network sends back the saved DHCP, fixed address and time server.
// Modified by sqidram (2026) for Haven-io: screen page control (/api/display/page: previous, next, hold, loop).
// Modified by sqidram (2026) for Haven-io (security notes S1-S3): request rules in network/web_auth_logic; uploads checked at their first part; Digest login checked by the board (nonce, counter, path); the setup network asks for the web password once it is set; a password change asks for the current one.
// Modified by sqidram (2026) for Haven-io: guest device list read from a named array (GCC 14 dangling-reference warning).
// Modified by sqidram (2026) for Haven-io: the latest log lines come from GET /api/logs, no longer one WebSocket message each.
#include "network/web_server.h"

#if defined(WEBSERVER)
#include "ArduinoJson.h"       // For creating JSON responses
#include "ESPAsyncWebServer.h" // Or WebServer.h if that's preferred for memory
#include <AsyncJson.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <LittleFS.h>
#include "core/file_system.h"
#include "core/safe_file.h"
#include <Update.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_system.h>   // esp_fill_random (Digest nonces)
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstdlib>
#include "core/console.h"
#include "core/firmware_version.h"
#include "protocol/iohc_crypto.h"
#include "devices/remote_1w.h"
#include "devices/remote_map.h"
#include "protocol/iohc_packet.h"
#include "core/log_buffer.h"
#include "network/mqtt.h"
#include "core/nvs.h"
#include "display/oled.h"
#include "network/version_info.h"
#include <WiFi.h>
#include "network/wifi_connection.h"
#include "network/guest_access.h"
#include "network/backup_upload_guard.h"
#include "network/web_auth_logic.h"
#include "network/fallback_settings.h"
#include <WebAuthentication.h>
#include "network/wifi_scan_logic.h"
#include "core/battery.h"
#include "core/power_saver.h"
#if defined(SYSLOG)
#include "network/syslog_client.h"
#endif
#include "core/tokens.h"

// Assume ESPAsyncWebServer for now.
// If you use WebServer.h, the setup and request handling will be different.
AsyncWebServer server(HTTP_LISTEN_PORT);
AsyncWebSocket ws("/ws");

static void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client,
                      AwsEventType type, void *arg, uint8_t *data,
                      size_t len) {
  if (type == WS_EVT_CONNECT) {
    // haven-io: positions are already updated by the iohcRemote1W timer;
    // recomputing them here (web task) caused simultaneous access (from djbenbe, commit 97979be).

    // Build a compact init message containing only device information
    JsonDocument doc;
    doc["type"] = "init";

    JsonArray devices = doc["devices"].to<JsonArray>();
    const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
    for (const auto &r : remotes) {
      JsonObject d = devices.add<JsonObject>();
      d["id"] = bytesToHexString(r.node, sizeof(r.node)).c_str();
      d["name"] = r.name.c_str();
      d["position"] = r.positionTracker.getPosition();
    }

    String payload;
    serializeJson(doc, payload);
    client->text(payload);
    // haven-io: the page then asks GET /api/logs for the latest log lines. Before, each line
    // was a WebSocket message, all prepared at once (~1.2 KB each until the page has them):
    // a page reload with 20 to 50 lines used 25 KB or more and could stop the board.
  }
}

// haven-io: messages to the web page go through a queue and a dedicated task.
// Before, the task writing the log (often the radio) sent on the network itself
// and could get stuck. If the queue is full, the message is dropped.
// (idea from djbenbe/miopen.io, commit 3ae26ca)
static QueueHandle_t s_wsSendQueue = nullptr;
static constexpr UBaseType_t WS_SEND_QUEUE_LEN = 32;

static void wsSendTask(void *) {
  for (;;) {
    char *payload = nullptr;
    if (xQueueReceive(s_wsSendQueue, &payload, portMAX_DELAY) == pdTRUE && payload) {
      if (ws.count() > 0) {
        ws.textAll(payload);
      }
      free(payload);
    }
  }
}

static void startWsSendTask() {
  if (s_wsSendQueue) return;
  s_wsSendQueue = xQueueCreate(WS_SEND_QUEUE_LEN, sizeof(char *));
  if (!s_wsSendQueue) {
    logError("WS send queue creation failed");
    return;
  }
  if (xTaskCreatePinnedToCore(wsSendTask, "wsSend", 4096, nullptr, 1, nullptr, tskNO_AFFINITY) != pdPASS) {
    logError("WS send task creation failed");
    vQueueDelete(s_wsSendQueue);
    s_wsSendQueue = nullptr;
  }
}

static void queueWsText(const String &payload) {
  if (!s_wsSendQueue) return;          // web server not started yet: nobody to notify
  char *copy = strdup(payload.c_str());
  if (!copy) return;
  if (xQueueSend(s_wsSendQueue, &copy, 0) != pdTRUE) {
    free(copy);                        // queue full: drop rather than block
  }
}

void broadcastLog(LogLevel level, const String &msg, time_t time) {
  JsonDocument doc;
  doc["type"] = "log";
  doc["message"] = msg;
  doc["level"] = logLevelName(level);  // haven-io (audit, architecture): the page no longer guesses it
  if (time) doc["time"] = static_cast<long long>(time);  // haven-io: real time (Unix seconds)
  String payload;
  serializeJson(doc, payload);
  queueWsText(payload);
}

void broadcastDevicePosition(const String &id, int position) {
  JsonDocument doc;
  doc["type"] = "position";
  doc["id"] = id;
  doc["position"] = position;
  String payload;
  serializeJson(doc, payload);
  queueWsText(payload);
}

void broadcastLastAddress(const String &addr) {
  JsonDocument doc;
  doc["type"] = "lastaddr";
  doc["address"] = addr;
  String payload;
  serializeJson(doc, payload);
  queueWsText(payload);
}

// haven-io (audit C1): web password, empty = none. Chosen on the setup page at the
// first installation, changed in Settings > System or with webPass (USB).
// Read by the web task, changed by the web task or the USB console (webPass): always
// through currentWebPassword() / storeWebPassword(), under the lock (audit: a change during a
// read could crash the board).
static std::string s_webPassword;
static std::mutex s_webPasswordMutex;
static bool isSetupPortalRequest(AsyncWebServerRequest *request);

static std::string currentWebPassword() {
  std::lock_guard<std::mutex> lock(s_webPasswordMutex);
  return s_webPassword;
}

static bool webPasswordSet() {
  std::lock_guard<std::mutex> lock(s_webPasswordMutex);
  return !s_webPassword.empty();
}

static void storeWebPassword(const std::string &password) {
  std::lock_guard<std::mutex> lock(s_webPasswordMutex);
  s_webPassword = password;
}

static void loadWebPassword() {
  std::string saved;
  storeWebPassword(nvs_read_string(NVS_KEY_WEB_PASSWORD, saved) ? saved : "");
}

static bool isValidWebPassword(const std::string &password) {
  return password.empty() ||
         (password.size() >= WEB_PASSWORD_MIN_LEN && password.size() <= WEB_PASSWORD_MAX_LEN);
}

bool setWebPassword(const std::string &password) {
  if (!isValidWebPassword(password)) return false;
  nvs_write_string(NVS_KEY_WEB_PASSWORD, password);
  storeWebPassword(password);
  logInfo("%s", password.empty() ? "Web password removed" : "Web password changed");
  return true;
}

// Structure describing a device entry returned to the web UI
struct Device {
  String id;
  String name;
};

template<class T>
using ArGetRequestHandlerFunction = std::function<void(AsyncWebServerRequest *request, T &root)>;
// haven-io: true once the handler chose a response (an error, for example). isSent() becomes true only
// when the response is on the wire, so testing it alone replaced every error with an empty 200.
static bool responded(const AsyncWebServerRequest *request) {
  return request->isSent() || request->getResponse() != nullptr;
}

ArRequestHandlerFunction _jsonGet(const ArGetRequestHandlerFunction<JsonVariant> handler) {
  return [handler] (AsyncWebServerRequest *request) {
      std::unique_ptr<AsyncJsonResponse> response(new AsyncJsonResponse());
      if (!response.get()) {
        request->send(500, "text/plain", "Internal Server Error");
        return;
      }

      handler(request, response->getRoot());

      if (!responded(request)) {
        response->setLength();
        request->send(response.release());
      }
  };
}

ArRequestHandlerFunction jsonGet(const ArGetRequestHandlerFunction<JsonObject> handler) {
  return _jsonGet([handler] (AsyncWebServerRequest *request, JsonVariant &root) {
    JsonObject json = root.to<JsonObject>();
    handler(request, json);
  });
}

ArRequestHandlerFunction jsonGet(const ArGetRequestHandlerFunction<JsonArray> handler) {
  return _jsonGet([handler] (AsyncWebServerRequest *request, JsonVariant &root) {
    JsonArray json = root.to<JsonArray>();
    handler(request, json);
  });
}

template<class T>
using ArPostRequestHandlerFunction = std::function<void(AsyncWebServerRequest *request, JsonObject &doc, T &root)>;
ArJsonRequestHandlerFunction _jsonPost(const ArPostRequestHandlerFunction<JsonVariant> handler) {
  return [handler] (AsyncWebServerRequest *request, JsonVariant &json) -> void {
    if (request->method() != HTTP_POST) {
      request->send(405, "text/plain", "Method Not Allowed");
      return;
    }

    JsonObject doc = json.as<JsonObject>();
    if (doc.isNull()) {
      request->send(400, "application/json",
                    "{\"success\":false, \"message\":\"Invalid JSON\"}");
      return;
    }

    std::unique_ptr<AsyncJsonResponse> response(new AsyncJsonResponse());
    if (!response.get()) {
      request->send(500, "text/plain", "Internal Server Error");
      return;
    }

    handler(request, doc, response->getRoot());

    if (!responded(request)) {
      response->setLength();
      request->send(response.release());
    }
  };
}

ArJsonRequestHandlerFunction jsonPost(const ArPostRequestHandlerFunction<JsonObject> handler) {
  return _jsonPost([handler] (AsyncWebServerRequest *request, JsonObject &doc, JsonVariant &root) {
    JsonObject json = root.to<JsonObject>();
    handler(request, doc, json);
  });
}

ArJsonRequestHandlerFunction jsonPost(const ArPostRequestHandlerFunction<JsonArray> handler) {
  return _jsonPost([handler] (AsyncWebServerRequest *request, JsonObject &doc, JsonVariant &root) {
    JsonArray json = root.to<JsonArray>();
    handler(request, doc, json);
  });
}

void handleApiDevices(AsyncWebServerRequest *request, JsonArray &root) {
  auto remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
  std::sort(remotes.begin(), remotes.end(),
            [](const IOHC::iohcRemote1W::remote &r1,
               const IOHC::iohcRemote1W::remote &r2) {
              return r1.name.compare(r2.name) < 0;
            });
  for (const auto &r : remotes) {
    JsonObject deviceObj = root.add<JsonObject>();
    deviceObj["id"] = bytesToHexString(r.node, sizeof(r.node)).c_str();
    deviceObj["name"] = r.name.c_str();
    deviceObj["description"] = r.description.c_str();
    deviceObj["position"] = r.positionTracker.getPosition();
    deviceObj["travel_time"] = r.travelTime;
    deviceObj["travel_time_down"] = r.travelTimeDown;  // haven-io: closing time
    deviceObj["paired"] = r.paired;
    deviceObj["active"] = r.paired;  // haven-io: read by the interface ("Active" checkbox)
    deviceObj["repeatOnNoResponse"] = r.repeatOnNoResponse;
    deviceObj["device_class"] = r.deviceClass.c_str();  // haven-io: Home Assistant type
    deviceObj["area"] = r.area.c_str();                 // haven-io: room ("" = none)
  }

  // Provide a generic command interface as last entry

}

void handleApiRemotes(AsyncWebServerRequest *request, JsonArray &root) {
  auto entries = IOHC::iohcRemoteMap::getInstance()->getEntries();
  std::sort(entries.begin(), entries.end(),
            [](const IOHC::iohcRemoteMap::entry &e1,
               const IOHC::iohcRemoteMap::entry &e2) {
              return e1.name.compare(e2.name) < 0;
            });
  for (const auto &e : entries) {
    JsonObject obj = root.add<JsonObject>();
    obj["id"] = bytesToHexString(e.node, sizeof(e.node)).c_str();
    obj["name"] = e.name.c_str();
    JsonArray devs = obj["devices"].to<JsonArray>();
    for (const auto &d : e.devices) {
      devs.add(d.c_str());
    }
  }
}

void handleDownloadDevices(AsyncWebServerRequest *request) {
  // haven-io (security note F5a): the file is no longer written at each order; written now,
  // the backup has the current sequence of each blind.
  IOHC::iohcRemote1W::getInstance()->save();
  if (fileExists(IOHC_1W_REMOTE)) {
    request->send(LittleFS, IOHC_1W_REMOTE, "application/json", true);
  } else {
    request->send(404, "application/json",
                  "{\"message\":\"1W.json not found\"}");
  }
}

void handleDownloadRemotes(AsyncWebServerRequest *request) {
  if (fileExists(REMOTE_MAP_FILE)) {
    request->send(LittleFS, REMOTE_MAP_FILE, "application/json", true);
  } else {
    request->send(404, "application/json",
                  "{\"message\":\"RemoteMap.json not found\"}");
  }
}

// haven-io (audit B6): restore of a backup (1W.json, RemoteMap.json). The file is
// received into a temporary file and checked (size, JSON object) before it replaces
// the real one. Before, it was written straight over the real file: a wrong or cut
// file lost the list of blinds.
static constexpr char UPLOAD_TEMP_FILE[] = "/upload.json.tmp";
static constexpr size_t MAX_BACKUP_FILE_SIZE = 32 * 1024;
// haven-io (audit): one upload at a time, and the checked file belongs to the request that
// sent it (network/backup_upload_guard). Before, a second upload (another tab) wrote into the
// same temporary file and the first one could restore the other's file.
static constexpr uint32_t BACKUP_UPLOAD_TIMEOUT_MS = 10000;  // an upload that stops sending is forgotten
static BackupUploadGuard s_backupUpload(BACKUP_UPLOAD_TIMEOUT_MS);

static bool uploadAllowed(AsyncWebServerRequest *request);

static void receiveBackupFile(AsyncWebServerRequest *request, size_t index, uint8_t *data,
                              size_t len, bool final) {
  if (!index) {
    if (!uploadAllowed(request)) return;  // its parts are ignored (not begun)
    if (!s_backupUpload.begin(request, millis())) return;  // another upload is running
    removeFile(UPLOAD_TEMP_FILE);
    request->_tempFile = LittleFS.open(UPLOAD_TEMP_FILE, "w");
  }
  if (!s_backupUpload.receiving(request, millis()) || !request->_tempFile) {
    return;  // refused, not opened, or already dropped as too big
  }
  if (index + len > MAX_BACKUP_FILE_SIZE) {
    request->_tempFile.close();
    removeFile(UPLOAD_TEMP_FILE);
    s_backupUpload.finish(request, false);
    return;
  }
  if (len) {
    request->_tempFile.write(data, len);
  }
  if (final) {
    request->_tempFile.close();
    File f = LittleFS.open(UPLOAD_TEMP_FILE, "r");
    JsonDocument doc;
    const bool valid = f && !deserializeJson(doc, f) && doc.is<JsonObject>();
    f.close();
    if (!valid) removeFile(UPLOAD_TEMP_FILE);
    s_backupUpload.finish(request, valid);
  }
}

// True when this request sent a checked file (which it may now use once).
static bool takeBackupUpload(AsyncWebServerRequest *request) {
  switch (s_backupUpload.take(request)) {
    case BackupUploadGuard::Result::Ok:
      return true;
    case BackupUploadGuard::Result::Busy:
      request->send(409, "application/json",
                    "{\"success\":false,\"message\":\"Another backup upload is in progress\"}");
      return false;
    case BackupUploadGuard::Result::Invalid:
      break;
  }
  request->send(400, "application/json",
                "{\"success\":false,\"message\":\"Invalid file: a JSON backup of 32 KB at most is expected\"}");
  return false;
}

void handleUploadDevicesDone(AsyncWebServerRequest *request) {
  if (!takeBackupUpload(request)) {
    return;
  }
  if (!IOHC::iohcRemote1W::getInstance()->restoreFrom(UPLOAD_TEMP_FILE)) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Devices file not restored: no valid device in it (devices kept)\"}");
    return;
  }
  IOHC::iohcRemoteMap::getInstance()->load();
  request->send(200, "application/json", "{\"message\":\"Devices file uploaded\"}");
}

void handleUploadDevicesFile(AsyncWebServerRequest *request, String filename,
                             size_t index, uint8_t *data, size_t len,
                             bool final) {
  receiveBackupFile(request, index, data, len, final);
}

void handleUploadRemotesDone(AsyncWebServerRequest *request) {
  if (!takeBackupUpload(request)) {
    return;
  }
  // haven-io (security note F5c): the old file stays until the new one is read as a remote map.
  if (!replaceFileChecked(REMOTE_MAP_FILE, UPLOAD_TEMP_FILE, [] { return IOHC::iohcRemoteMap::getInstance()->load(); })) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Remotes file not restored: not a remote map (remotes kept)\"}");
    return;
  }
  request->send(200, "application/json", "{\"message\":\"Remotes file uploaded\"}");
}

void handleUploadRemotesFile(AsyncWebServerRequest *request, String filename,
                             size_t index, uint8_t *data, size_t len,
                             bool final) {
  receiveBackupFile(request, index, data, len, final);
}

void handleApiCommand(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  String deviceId = doc["deviceId"] | "";
  String command = doc["command"] | "";

  if (command.isEmpty()) {
    request->send(400, "application/json",
                  "{\"success\":false, \"message\":\"Missing command\"}");
    return;
  }

  Tokens segments;
  tokenize(command.c_str(), ' ', segments);
  if (segments.empty()) {
    request->send(400, "application/json",
                  "{\"success\":false, \"message\":\"Invalid command\"}");
    return;
  }

  deviceId.toLowerCase();
  if (!deviceId.isEmpty()) {
    const std::string description = IOHC::iohcRemote1W::getInstance()->descriptionOf(deviceId.c_str());
    if (description.empty()) {
      request->send(400, "application/json",
                    "{\"success\":false, \"message\":\"Unknown device\"}");
      return;
    }
    segments.insert(segments.begin() + 1, description);
  }

  // haven-io (audit E3): same entry point as the USB console, one command at a time.
  const bool success = Cmd::execute(segments);
  const String message = success ? "Command executed" : "Unknown command";

  if (success) logInfo("%s", message.c_str());
  else logWarning("%s", message.c_str());

  root["success"] = success;
  root["message"] = message;
}

// Open, stop or close one device, for /api/action and /api/guest/action.
// guest: the order comes from the guest page (shown in the log).
static void sendDeviceAction(AsyncWebServerRequest *request, String deviceId, String action,
                             JsonObject &root, bool guest) {
  deviceId.toLowerCase();
  action.toLowerCase();

  if (deviceId.isEmpty() || action.isEmpty()) {
    request->send(
        400, "application/json",
        "{\"success\":false, \"message\":\"Missing deviceId or action\"}");
    return;
  }

  const auto &remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
  auto it = std::find_if(remotes.begin(), remotes.end(),
                         [&](const IOHC::iohcRemote1W::remote &r) {
    return bytesToHexString(r.node, sizeof(r.node)) == deviceId.c_str();
  });
  if (it == remotes.end()) {
    request->send(400, "application/json",
                  "{\"success\":false, \"message\":\"Unknown device\"}");
    return;
  }

  IOHC::RemoteButton btn;
  if (action == "open")
    btn = IOHC::RemoteButton::Open;
  else if (action == "close")
    btn = IOHC::RemoteButton::Close;
  else if (action == "stop")
    btn = IOHC::RemoteButton::Stop;
  else {
    request->send(400, "application/json",
                  "{\"success\":false, \"message\":\"Invalid action\"}");
    return;
  }

  Tokens t;
  t.push_back(action.c_str());
  t.push_back(it->description);
  IOHC::iohcRemote1W::getInstance()->cmd(btn, &t);
  broadcastDevicePosition(deviceId,
                          static_cast<int>(it->positionTracker.getPosition()));

  String msg = "Action " + action + " sent to " + String(it->name.c_str());
  logInfo("%s%s", guest ? "Guest page: " : "", msg.c_str());

  root["success"] = true;
  root["message"] = msg;
}

void handleApiAction(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  sendDeviceAction(request, doc["deviceId"] | "", doc["action"] | "", root, false);
}

void handleApiInfo(AsyncWebServerRequest *request, JsonObject &root) {
  appendVersionInfo(root);
  // haven-io: uptime, build date and whether web update is possible
  // (from djbenbe/miopen.io, commits f1e4767 and 4a0f955).
  root["uptimeSeconds"] = static_cast<uint32_t>(esp_timer_get_time() / 1000000ULL);
#ifdef FIRMWARE_BUILD_TIME
  root["buildTime"] = FIRMWARE_BUILD_TIME;
#else
  root["buildTime"] = __DATE__ " " __TIME__;
#endif
  const esp_partition_t *runningPartition = esp_ota_get_running_partition();
  const esp_partition_t *nextPartition = esp_ota_get_next_update_partition(nullptr);
  const bool otaAvailable = nextPartition &&
      (!runningPartition || nextPartition->address != runningPartition->address);
  root["otaAvailable"] = otaAvailable;
  root["otaRunningPartition"] = runningPartition ? runningPartition->label : "";
  root["otaNextPartition"] = nextPartition ? nextPartition->label : "";
  root["webPasswordSet"] = webPasswordSet();  // the interface reminds to set one
  // haven-io (audit): memory, to watch fragmentation over long uptimes (bytes). A largest
  // block that keeps shrinking while the free memory stays the same means fragmentation.
  root["heapFree"] = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_8BIT));
  root["heapMinFree"] = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
  root["heapLargestBlock"] = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

// haven-io: same fields as the WebSocket "log" message; sent at the network's pace.
void handleApiLogs(AsyncWebServerRequest *request, JsonArray &root) {
  for (const auto &entry : getLogMessages()) {
    JsonObject line = root.add<JsonObject>();
    line["message"] = entry.text;
    line["level"] = logLevelName(entry.level);
    if (entry.time) line["time"] = static_cast<long long>(entry.time);
  }
}

void handleApiLastAddr(AsyncWebServerRequest *request, JsonObject &root) {
  const IOHC::Address3 addr = IOHC::lastFromAddress.load();
  root["address"] = bytesToHexString(addr.b, sizeof(addr.b)).c_str();
}

// haven-io: a single function to "answer, wait, then restart"
// (before: the same block copied for the firmware and the filesystem).
static void scheduleRestart(const char *taskName, uint32_t delayMs = 3000) {
  static std::atomic<bool> rebootScheduled{false};
  static uint32_t s_restartDelayMs = 3000;
  if (!rebootScheduled.exchange(true)) {
    s_restartDelayMs = delayMs;
    xTaskCreate(
      [](void *) {
        vTaskDelay(pdMS_TO_TICKS(s_restartDelayMs));
        ESP.restart();
      },
      taskName,
      2048,
      nullptr,
      5,
      nullptr
    );
  }
}

static bool isValidHostname(const String &hostname) {
  if (hostname.length() == 0 || hostname.length() > 31) {
    return false;
  }
  for (size_t i = 0; i < hostname.length(); ++i) {
    const char c = hostname.charAt(i);
    if (!isalnum(c) && c != '-') {
      return false;
    }
  }
  return hostname.charAt(0) != '-' && hostname.charAt(hostname.length() - 1) != '-';
}

static bool isValidIpString(const String &value) {
  IPAddress ip;
  return value.length() > 0 && ip.fromString(value);
}

// Saved network setting, or the fallback when it is missing or empty.
static String savedNetworkSetting(const char *key, const String &fallback) {
  std::string value;
  return nvs_read_string(key, value) && !value.empty() ? String(value.c_str()) : fallback;
}

// Sends back the saved settings (before, DHCP and SNTP were always the defaults:
// saving the Network tab again switched a fixed address back to DHCP).
void handleApiNetworkGet(AsyncWebServerRequest *request, JsonObject &root) {
  bool dhcp = true;
  nvs_read_bool(NVS_KEY_NET_DHCP, dhcp);
  root["hostname"] = WiFi.getHostname() ? WiFi.getHostname() : DEVICE_HOSTNAME;
  root["dhcp"] = dhcp;
  root["connected"] = WiFi.status() == WL_CONNECTED;
  // Fixed address: the saved values; DHCP: the ones given by the router.
  root["ip"] = dhcp ? WiFi.localIP().toString() : savedNetworkSetting(NVS_KEY_NET_IP, WiFi.localIP().toString());
  root["mask"] = dhcp ? WiFi.subnetMask().toString() : savedNetworkSetting(NVS_KEY_NET_MASK, WiFi.subnetMask().toString());
  root["gateway"] = dhcp ? WiFi.gatewayIP().toString() : savedNetworkSetting(NVS_KEY_NET_GW, WiFi.gatewayIP().toString());
  root["dns1"] = dhcp ? WiFi.dnsIP(0).toString() : savedNetworkSetting(NVS_KEY_NET_DNS1, "");
  root["dns2"] = dhcp ? WiFi.dnsIP(1).toString() : savedNetworkSetting(NVS_KEY_NET_DNS2, "");
  root["sntp"] = savedNetworkSetting(NVS_KEY_NET_SNTP, DEFAULT_SNTP_SERVER);
}

void handleApiNetworkSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  String hostname = doc["hostname"] | DEVICE_HOSTNAME;
  bool dhcp = doc["dhcp"] | true;
  String ip = doc["ip"] | "";
  String mask = doc["mask"] | "";
  String gateway = doc["gateway"] | "";
  String dns1 = doc["dns1"] | "";
  String dns2 = doc["dns2"] | "";
  String sntp = doc["sntp"] | "";
  hostname.trim(); ip.trim(); mask.trim(); gateway.trim(); dns1.trim(); dns2.trim(); sntp.trim();

  if (!isValidHostname(hostname)) {
    request->send(400, "application/json", "{\"success\":false,\"message\":\"Invalid hostname\"}");
    return;
  }

  if (!dhcp) {
    if (!isValidIpString(ip) || !isValidIpString(mask) || !isValidIpString(gateway)) {
      request->send(400, "application/json", "{\"success\":false,\"message\":\"Static IP, mask and gateway are required\"}");
      return;
    }
    if ((!dns1.isEmpty() && !isValidIpString(dns1)) || (!dns2.isEmpty() && !isValidIpString(dns2))) {
      request->send(400, "application/json", "{\"success\":false,\"message\":\"Invalid DNS address\"}");
      return;
    }
  }

  nvs_write_string(NVS_KEY_NET_HOST, std::string(hostname.c_str()));
  nvs_write_bool(NVS_KEY_NET_DHCP, dhcp);
  nvs_write_string(NVS_KEY_NET_IP, std::string(ip.c_str()));
  nvs_write_string(NVS_KEY_NET_MASK, std::string(mask.c_str()));
  nvs_write_string(NVS_KEY_NET_GW, std::string(gateway.c_str()));
  nvs_write_string(NVS_KEY_NET_DNS1, std::string(dns1.c_str()));
  nvs_write_string(NVS_KEY_NET_DNS2, std::string(dns2.c_str()));
  nvs_write_string(NVS_KEY_NET_SNTP, std::string(sntp.c_str()));

  root["success"] = true;
  root["message"] = "Network config saved, rebooting";
  root["dhcp"] = dhcp;
  root["hostname"] = hostname;
  scheduleRestart("net-reboot");
}

void handleApiFallbackGet(AsyncWebServerRequest *request, JsonObject &root) {
  bool enabled = true;
  uint16_t bootRetries = FALLBACK_BOOT_RETRIES;
  uint16_t runRetries = FALLBACK_RUN_RETRIES;
  uint16_t timeout = FALLBACK_TIMEOUT_S;
  nvs_read_bool(NVS_KEY_FB_ENABLED, enabled);
  nvs_read_u16(NVS_KEY_FB_BOOT, bootRetries);
  nvs_read_u16(NVS_KEY_FB_RUN, runRetries);
  nvs_read_u16(NVS_KEY_FB_TIMEOUT, timeout);
  root["enabled"] = enabled;
  root["retriesBoot"] = bootRetries;
  root["retriesRunning"] = runRetries;
  root["timeout"] = timeout;
}

void handleApiFallbackSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  nvs_write_bool(NVS_KEY_FB_ENABLED, doc["enabled"] | true);
  // haven-io (security note F5g): values brought back into their range.
  nvs_write_u16(NVS_KEY_FB_BOOT, clampFallbackRetries(doc["retriesBoot"] | static_cast<long>(FALLBACK_BOOT_RETRIES)));
  nvs_write_u16(NVS_KEY_FB_RUN, clampFallbackRetries(doc["retriesRunning"] | static_cast<long>(FALLBACK_RUN_RETRIES)));
  nvs_write_u16(NVS_KEY_FB_TIMEOUT, clampFallbackTimeout(doc["timeout"] | static_cast<long>(FALLBACK_TIMEOUT_S)));
  root["success"] = true;
  root["message"] = "Fallback AP settings saved";
}

void handleApiWifiGet(AsyncWebServerRequest *request, JsonObject &root) {
  root["ssid"] = getConfiguredWiFiSSID();
  root["connected"] = WiFi.status() == WL_CONNECTED;
  root["currentSsid"] = WiFi.SSID();
  root["ip"] = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "";
  root["rssi"] = wifiStatus.rssi.load();
  root["quality"] = wifiStatus.signalStrengthPercent.load();
  root["webPasswordSet"] = webPasswordSet();  // setup page: password required if false
}

// haven-io (audit): the scan runs in the background (steps in network/wifi_scan_logic).
// Before, two blocking scans (up to ~5 s) froze the web server, the WebSocket and MQTT, and
// could trip the AsyncTCP watchdog. The page calls again while "scanning" is true.
static constexpr uint32_t WIFI_SCAN_RESULT_MAX_AGE_MS = 30000;  // older results are not reused
static WifiScanState s_wifiScan;

static bool startWifiScan(bool showHidden) {
  WiFi.scanDelete();
  // haven-io: do not cut the setup network during the scan
  // (before: WiFi.mode(WIFI_STA), which closed the access point).
  WiFi.enableSTA(true);
  s_wifiScan.started = WiFi.scanNetworks(true, showHidden) == WIFI_SCAN_RUNNING;
  s_wifiScan.startedAtMs = millis();
  return s_wifiScan.started;
}

void handleApiWifiScan(AsyncWebServerRequest *request, JsonObject &root) {
  int count = WiFi.scanComplete();
  const WifiScanStep step = nextWifiScanStep(s_wifiScan, count == WIFI_SCAN_RUNNING, count, millis(),
                                             WIFI_SCAN_RESULT_MAX_AGE_MS);
  if (step == WifiScanStep::Wait) {
    root["scanning"] = true;
    return;
  }
  if (step != WifiScanStep::Report) {
    if (startWifiScan(step == WifiScanStep::StartHidden)) {
      root["scanning"] = true;
      return;
    }
    count = WIFI_SCAN_FAILED;
  }

  root["scanning"] = false;
  root["count"] = count;
  root["status"] = WiFi.status();
  root["connected"] = WiFi.status() == WL_CONNECTED;
  root["ssid"] = WiFi.SSID();
  JsonArray networks = root["networks"].to<JsonArray>();

  for (int i = 0; i < count; ++i) {
    const String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) {
      continue;
    }
    JsonObject item = networks.add<JsonObject>();
    item["ssid"] = ssid;
    item["rssi"] = WiFi.RSSI(i);
    item["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    item["channel"] = WiFi.channel(i);
  }
  WiFi.scanDelete();
}

void handleApiWifiSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  String ssid = doc["ssid"] | "";
  String password = doc["password"] | "";
  ssid.trim();

  if (ssid.isEmpty() || ssid.length() > 32) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"SSID is required and must be 32 characters or less\"}");
    return;
  }
  if (password.length() > 64) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Password is too long\"}");
    return;
  }

  // haven-io: the setup page also sets the web password. On the setup network it is
  // required while the board has none, so every board gets its own from the start.
  // It can never replace an existing one: the setup network is open to anyone nearby
  // (change it in Settings > System, or webPass on the USB console).
  const std::string webPassword = doc["webPassword"] | "";
  if (!isValidWebPassword(webPassword)) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Web password: 8 to 64 characters\"}");
    return;
  }
  if (!webPassword.empty() && webPasswordSet()) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"A web password is already set: change it in Settings > System\"}");
    return;
  }
  if (webPassword.empty() && !webPasswordSet() && isSetupPortalRequest(request)) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Choose a password for the web interface\"}");
    return;
  }
  if (!webPassword.empty()) {
    setWebPassword(webPassword);
  }

  saveWiFiCredentials(ssid, password);
  root["success"] = true;
  root["message"] = "WiFi settings saved, rebooting";
  root["ssid"] = ssid;
  scheduleRestart("wifi-reboot");
}

static bool jsonToBool(JsonVariant variant, bool &value) {
  if (variant.is<bool>()) {
    value = variant.as<bool>();
    return true;
  }
  if (variant.is<int>() || variant.is<long>() || variant.is<unsigned long>() ||
      variant.is<uint8_t>() || variant.is<uint16_t>() || variant.is<uint32_t>()) {
    value = variant.as<long>() != 0;
    return true;
  }
  if (variant.is<const char *>()) {
    const char *text = variant.as<const char *>();
    if (!text) {
      return false;
    }
    String normalized = String(text);
    normalized.toLowerCase();
    if (normalized == "true" || normalized == "1" || normalized == "yes" ||
        normalized == "on") {
      value = true;
      return true;
    }
    if (normalized == "false" || normalized == "0" || normalized == "no" ||
        normalized == "off") {
      value = false;
      return true;
    }
  }
  return false;
}

#if defined(SSD1306_DISPLAY)
// haven-io: the page shown on the screen, controlled from the web interface.
static void addDisplayPage(JsonObject &root) {
  const DisplayPageState state = getDisplayPage();
  JsonObject page = root["page"].to<JsonObject>();
  page["index"] = state.index;
  page["count"] = state.count;
  page["held"] = state.held;
  page["title"] = state.title;
}

void handleApiDisplayGet(AsyncWebServerRequest *request, JsonObject &root) {
  const bool enabled = isDisplayEnabled();
  root["enabled"] = enabled;
  addDisplayPage(root);
}

// haven-io: previous or next page, hold the screen on a page, loop again.
static void handleApiDisplayPage(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  const String action = doc["action"] | "";
  DisplayPageAction pageAction;
  if (action == "previous") pageAction = DisplayPageAction::Previous;
  else if (action == "next") pageAction = DisplayPageAction::Next;
  else if (action == "hold") pageAction = DisplayPageAction::Hold;
  else if (action == "loop") pageAction = DisplayPageAction::Loop;
  else {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Invalid action: previous, next, hold or loop\"}");
    return;
  }
  displayPageAction(pageAction);
  root["success"] = true;
  root["enabled"] = isDisplayEnabled();
  addDisplayPage(root);
}

// haven-io: power saving on battery, and the battery state shown next to the setting.
// "available" is false on boards without battery measurement (Heltec V2).
static void handleApiPowerGet(AsyncWebServerRequest *request, JsonObject &root) {
  const BatteryStatus battery = getBatteryStatus();
  root["available"] = battery.measured;
  root["enabled"] = isPowerSaveEnabled();
  root["active"] = isPowerSaveActive();
  root["batteryPresent"] = battery.present;
  root["onBattery"] = runsOnBattery(battery);
  root["percent"] = battery.percent;
  root["millivolts"] = battery.millivolts;
  root["low"] = batteryLow(battery, LOW_BATTERY_PERCENT);
}
static void handleApiPowerSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  bool enabled = isPowerSaveEnabled();
  if (!doc["enabled"].is<JsonVariant>() || !jsonToBool(doc["enabled"], enabled)) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Invalid enabled value\"}");
    return;
  }
  setPowerSaveEnabled(enabled);
  logInfo("Power saving on battery %s", enabled ? "enabled" : "disabled");
  root["success"] = true;
  root["message"] = "Power saving updated";
  root["enabled"] = enabled;
}
void handleApiDisplaySet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  bool enabled = isDisplayEnabled();
  if (!doc["enabled"].is<JsonVariant>() || !jsonToBool(doc["enabled"], enabled)) {
    request->send(400, "application/json",
                  "{\"success\":false,\"message\":\"Invalid enabled value\"}");
    return;
  }

  setDisplayEnabled(enabled);

  root["success"] = true;
  root["message"] = "Display configuration updated";
  root["enabled"] = isDisplayEnabled();
  addDisplayPage(root);
}
#endif

#if defined(SYSLOG)
void handleApiSyslogGet(AsyncWebServerRequest *request, JsonObject &root) {
  initSyslog();

  root["enabled"] = syslog_enabled;
  root["server"] = syslog_server.c_str();
  root["port"] = syslog_port;
  root["tag"] = syslog_tag.c_str();
}

void handleApiSyslogSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  initSyslog();

  bool enabledChanged = false;
  bool serverChanged = false;
  bool portChanged = false;

  if (doc["enabled"].is<JsonVariant>()) {
    bool newEnabled = syslog_enabled;
    if (!jsonToBool(doc["enabled"], newEnabled)) {
      request->send(400, "application/json",
                    "{\"success\":false,\"message\":\"Invalid enabled value\"}");
      return;
    }
    if (newEnabled != syslog_enabled) {
      syslog_enabled = newEnabled;
      nvs_write_bool(NVS_KEY_SYSLOG_ENABLED, syslog_enabled);
      enabledChanged = true;
    }
  }

  if (doc["server"].is<JsonVariant>()) {
    String newServer = doc["server"] | "";
    if (newServer != syslog_server.c_str()) {
      syslog_server = newServer.c_str();
      nvs_write_string(NVS_KEY_SYSLOG_SERVER, syslog_server);
      serverChanged = true;
    }
  }

  if (doc["port"].is<JsonVariant>()) {
    int portValue = -1;
    JsonVariant portVariant = doc["port"];
    if (portVariant.is<uint16_t>() || portVariant.is<int>() ||
        portVariant.is<long>() || portVariant.is<unsigned long>()) {
      portValue = portVariant.as<int>();
    } else if (portVariant.is<const char *>()) {
      portValue = atoi(portVariant.as<const char *>());
    }

    if (portValue <= 0 || portValue > 65535) {
      request->send(400, "application/json",
                    "{\"success\":false,\"message\":\"Invalid port value\"}");
      return;
    }

    if (syslog_port != static_cast<uint16_t>(portValue)) {
      syslog_port = static_cast<uint16_t>(portValue);
      nvs_write_u16(NVS_KEY_SYSLOG_PORT, syslog_port);
      portChanged = true;
    }
  }

  if (doc["tag"].is<JsonVariant>()) {
    String newTag = doc["tag"] | "";
    // Sanitise: keep only alphanumeric and hyphen, truncate to 20 chars
    String sanitised;
    for (char c : newTag) {
      if (isalnum(c) || c == '-') sanitised += c;
      if (sanitised.length() >= 20) break;
    }
    if (sanitised != syslog_tag.c_str()) {
      syslog_tag = sanitised.c_str();
      nvs_write_string(NVS_KEY_SYSLOG_TAG, syslog_tag);
    }
  }

  if (enabledChanged || serverChanged || portChanged) {
    resetSyslog();
    if (syslog_enabled) {
      initSyslog();
    }
  }

  root["success"] = true;
  root["message"] = "Syslog configuration updated";
  root["enabled"] = syslog_enabled;
  root["server"] = syslog_server.c_str();
  root["port"] = syslog_port;
  root["tag"] = syslog_tag.c_str();
}

void handleApiSyslogTest(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  if (!syslog_enabled) {
    root["success"] = false;
    root["message"] = "Syslog is disabled";
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    root["success"] = false;
    root["message"] = "WiFi not connected";
    return;
  }
  sendSyslog("Test message from web UI", 6);
  root["success"] = true;
  root["message"] = "Test message sent";
}
#endif

#if defined(MQTT)
// haven-io (audit E2): settings read and changed through mqtt.cpp (under its lock);
// the MQTT task reconnects by itself (before: the client was reconfigured from here).
void handleApiMqttGet(AsyncWebServerRequest *request, JsonObject &root) {
  const MqttSettings s = getMqttSettings();
  root["server"] = s.server.c_str();
  root["user"] = s.user.c_str();
  // haven-io (audit C3): the password is never sent back, only whether one is saved.
  root["passwordSet"] = !s.password.empty();
  root["discovery"] = s.discoveryTopic.c_str();
  root["clientId"] = s.clientId.c_str();
  root["port"] = s.port;
}

void handleApiMqttSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  String server = doc["server"] | "";
  String user = doc["user"] | "";
  String password = doc["password"] | "";
  String discovery = doc["discovery"] | "";
  String clientId = doc["clientId"] | "";
  int portValue = -1;
  if (doc["port"].is<JsonVariant>()) {
    JsonVariant portVariant = doc["port"];
    if (portVariant.is<uint16_t>() || portVariant.is<int>() || portVariant.is<long>()) {
      portValue = portVariant.as<int>();
    } else if (portVariant.is<const char*>()) {
      portValue = atoi(portVariant.as<const char*>());
    }
  }

  // An empty field keeps the saved value, except the user: haven-io (audit B7): "user"
  // sent empty removes it, and "clearPassword": true removes the password (before,
  // neither could be removed). The password is never sent back, so empty keeps it.
  MqttSettings s = getMqttSettings();
  if (!server.isEmpty()) s.server = server.c_str();
  if (doc["user"].is<const char *>()) s.user = user.c_str();
  if (!password.isEmpty()) s.password = password.c_str();
  if (doc["clearPassword"] | false) s.password.clear();
  if (!discovery.isEmpty()) s.discoveryTopic = discovery.c_str();
  if (!clientId.isEmpty()) s.clientId = clientId.c_str();
  if (portValue > 0 && portValue <= 65535) s.port = static_cast<uint16_t>(portValue);
  setMqttSettings(s);

  root["success"] = true;
  root["message"] = "MQTT configuration updated";
}
#endif

// haven-io: update controls from the interface (from djbenbe, commit 4a0f955)
static bool s_firmwareUploadFailed = false;
static char s_firmwareUploadError[160] = "";
static uint32_t s_firmwareTargetAddress = 0;
// haven-io (security note S1): the request whose firmware or file system image is being
// written. The parts of any other request (refused, or sent while one runs) are ignored.
static const AsyncWebServerRequest *s_updateRequest = nullptr;

// First part of a firmware or file system upload: true when this request may write.
static bool beginUpdateUpload(AsyncWebServerRequest *request) {
  if (!uploadAllowed(request)) return false;
  if (s_updateRequest != nullptr) {
    logWarning("Update upload refused: another one is running");
    return false;
  }
  s_updateRequest = request;
  request->onDisconnect([request]() {
    if (s_updateRequest != request) return;
    if (Update.isRunning()) Update.abort();  // cut upload: the slot is not selected
    s_updateRequest = nullptr;
  });
  return true;
}

// Answer of a firmware or file system upload: false (already answered) when this request
// wrote nothing.
static bool updateUploadedBy(AsyncWebServerRequest *request) {
  if (request == s_updateRequest) return true;
  request->send(409, "application/json",
                "{\"success\":false,\"message\":\"No update received (another one is running?)\"}");
  return false;
}

static void setFirmwareUploadError(const char *message) {
  s_firmwareUploadFailed = true;
  snprintf(s_firmwareUploadError, sizeof(s_firmwareUploadError), "%s", message);
  logError("Firmware update: %s", message);
}

void handleFirmwareUpdate(AsyncWebServerRequest *request) {
  if (!updateUploadedBy(request)) return;
  if (s_firmwareUploadFailed || Update.hasError()) {
    JsonDocument doc;
    doc["message"] = s_firmwareUploadError[0] ? s_firmwareUploadError : "Firmware update failed";
    String body;
    serializeJson(doc, body);
    request->send(500, "application/json", body);
  } else {
    request->send(200, "application/json",
                  "{\"message\":\"Firmware update successful, rebooting\"}");
    scheduleRestart("reboot", 1000);
  }
}

void handleFirmwareUpload(AsyncWebServerRequest *request, String filename,
                          size_t index, uint8_t *data, size_t len,
                          bool final) {
  if (!index) {
    if (!beginUpdateUpload(request)) return;
    logInfo("Firmware upload start: %s", filename.c_str());
    s_firmwareUploadFailed = false;
    s_firmwareUploadError[0] = '\0';
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
    if (!next || (running && next->address == running->address)) {
      setFirmwareUploadError("Web firmware update is not possible on this board (no second firmware slot). Use USB or the web flasher.");
      return;
    }
    s_firmwareTargetAddress = next->address;
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
      setFirmwareUploadError("Could not start firmware update");
      return;
    }
  }
  if (request != s_updateRequest || s_firmwareUploadFailed) {
    return;
  }
  if (!Update.hasError()) {
    if (Update.write(data, len) != len) {
      Update.printError(Serial);
    }
  }
  if (final) {
    if (!Update.end(true)) {
      Update.printError(Serial);
      setFirmwareUploadError("Firmware file rejected (incomplete or wrong board?)");
      return;
    }
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (!boot || boot->address != s_firmwareTargetAddress) {
      setFirmwareUploadError("Firmware written but the new slot was not selected for boot");
      return;
    }
    logInfo("Firmware upload complete: %u bytes", static_cast<unsigned>(index + len));
  }
}

void handleFilesystemUpdate(AsyncWebServerRequest *request) {
  if (!updateUploadedBy(request)) return;
  if (Update.hasError()) {
    request->send(500, "application/json",
                  "{\"message\":\"Filesystem update failed\"}");
    LittleFS.begin();
  } else {
    request->send(200, "application/json",
                  "{\"message\":\"Filesystem update successful, rebooting\"}");
    scheduleRestart("reboot", 1000);
  }
}

void handleFilesystemUpload(AsyncWebServerRequest *request, String filename,
                            size_t index, uint8_t *data, size_t len,
                            bool final) {
  if (!index) {
    if (!beginUpdateUpload(request)) return;
    logInfo("Filesystem upload start: %s", filename.c_str());
    LittleFS.end();
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_SPIFFS)) {
      Update.printError(Serial);
      return;
    }
  }
  if (request != s_updateRequest) return;
  if (!Update.hasError()) {
    if (len && Update.write(data, len) != len) {
      Update.printError(Serial);
    }
  }
  if (final) {
    if (!Update.end(true)) {
      Update.printError(Serial);
    } else {
      logInfo("Filesystem upload complete: %u bytes", static_cast<unsigned>(index + len));
    }
  }
}

// haven-io: interface "Restart" button (from djbenbe, commit d33b10d)
void handleApiReboot(AsyncWebServerRequest *request) {
  logInfo("Reboot requested from web interface");
  request->send(200, "application/json", "{\"success\":true,\"message\":\"Rebooting\"}");
  scheduleRestart("api-reboot");
}

// haven-io: in setup mode (open SETUP_AP_SSID network), visitors of this network can only
// reach the setup page and the Wi-Fi/network API (webauth::isSetupPortalPathAllowed).
// Any other address (phone connectivity checks, other sites) is redirected to the page:
// this is what opens it automatically ("captive portal").
// True when the request arrives through the setup network (SETUP_AP_SSID).
static bool isSetupPortalRequest(AsyncWebServerRequest *request) {
  return isSetupPortalActive() && request->client() != nullptr &&
         request->client()->localIP() == setupPortalIP();
}

static void setupPortalGuard(AsyncWebServerRequest *request, ArMiddlewareNext next) {
  if (!isSetupPortalRequest(request)) {
    next();  // normal operation (home network)
    return;
  }

  const String setupUrl = "http://" + setupPortalIP().toString() + "/setup.html";
  if (request->host() != setupPortalIP().toString()) {
    request->redirect(setupUrl);
    return;
  }
  if (webauth::isSetupPortalPathAllowed(request->url().c_str())) {
    next();
    return;
  }
  if (request->url().startsWith("/api/")) {
    request->send(403, "application/json",
                  "{\"success\":false,\"message\":\"Not available in setup mode\"}");
    return;
  }
  request->redirect(setupUrl);
}

// ---- haven-io: guest page ----
// A page with only some devices (open / stop / close), without the web password,
// for the guests of the house. It answers only from the home network: the request
// arrives on the board's Wi-Fi address and comes from the same network. Never from the
// setup network or the fallback access point, never from the Internet.
static bool s_guestEnabled = false;
static std::vector<std::string> s_guestDevices;

static void loadGuestAccess() {
  bool enabled = false;
  s_guestEnabled = nvs_read_bool(NVS_KEY_GUEST_ENABLED, enabled) && enabled;
  std::string list;
  s_guestDevices = nvs_read_string(NVS_KEY_GUEST_DEVICES, list) ? parseGuestDevices(list) : std::vector<std::string>{};
}

static bool isHomeNetworkRequest(AsyncWebServerRequest *request) {
  AsyncClient *client = request->client();
  if (client == nullptr || !WiFi.isConnected() || !(client->localIP() == WiFi.localIP())) return false;
  return isSameSubnet(static_cast<uint32_t>(client->remoteIP()), static_cast<uint32_t>(WiFi.localIP()),
                      static_cast<uint32_t>(WiFi.subnetMask()));
}

static bool isGuestDevice(const std::string &id) {
  return std::find(s_guestDevices.begin(), s_guestDevices.end(), id) != s_guestDevices.end();
}

// The guest API answers only while the page is on, and only on the home network.
static bool guestApiRefused(AsyncWebServerRequest *request) {
  if (s_guestEnabled && isHomeNetworkRequest(request)) return false;
  request->send(403, "application/json", "{\"success\":false,\"message\":\"Guest page not available\"}");
  return true;
}

void handleApiGuestDevices(AsyncWebServerRequest *request, JsonArray &root) {
  if (guestApiRefused(request)) return;
  auto remotes = IOHC::iohcRemote1W::getInstance()->getRemotes();
  std::sort(remotes.begin(), remotes.end(),
            [](const IOHC::iohcRemote1W::remote &r1, const IOHC::iohcRemote1W::remote &r2) {
              return r1.name.compare(r2.name) < 0;
            });
  for (const auto &r : remotes) {
    const std::string id = bytesToHexString(r.node, sizeof(r.node));
    if (!r.paired || !isGuestDevice(id)) continue;
    JsonObject deviceObj = root.add<JsonObject>();
    deviceObj["id"] = id.c_str();
    deviceObj["name"] = r.name.c_str();
    deviceObj["position"] = r.positionTracker.getPosition();
    deviceObj["device_class"] = r.deviceClass.c_str();
    deviceObj["area"] = r.area.c_str();
  }
}

void handleApiGuestAction(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  if (guestApiRefused(request)) return;
  String deviceId = doc["deviceId"] | "";
  deviceId.toLowerCase();
  if (!isGuestDevice(deviceId.c_str())) {
    request->send(403, "application/json", "{\"success\":false,\"message\":\"Device not available on the guest page\"}");
    return;
  }
  sendDeviceAction(request, deviceId, doc["action"] | "", root, true);
}

void handleApiGuestGet(AsyncWebServerRequest *request, JsonObject &root) {
  root["enabled"] = s_guestEnabled;
  JsonArray devices = root["devices"].to<JsonArray>();
  for (const auto &id : s_guestDevices) devices.add(id.c_str());
}

void handleApiGuestSet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  bool enabled = s_guestEnabled;
  if (doc["enabled"].is<bool>()) enabled = doc["enabled"].as<bool>();
  std::vector<std::string> ids = s_guestDevices;
  if (doc["devices"].is<JsonArray>()) {
    std::string list;
    const JsonArray devices = doc["devices"].as<JsonArray>();
    for (JsonVariant v : devices) {
      const char *id = v.as<const char *>();
      if (!list.empty()) list += ',';
      list += id != nullptr ? id : "";
    }
    ids = parseGuestDevices(list);
  }
  nvs_write_bool(NVS_KEY_GUEST_ENABLED, enabled);
  nvs_write_string(NVS_KEY_GUEST_DEVICES, joinGuestDevices(ids));
  s_guestEnabled = enabled;
  s_guestDevices = ids;
  logInfo("Guest page %s (%u devices)", enabled ? "on" : "off", static_cast<unsigned>(ids.size()));
  root["success"] = true;
  root["message"] = enabled ? "Guest page on" : "Guest page off";
  handleApiGuestGet(request, root);
}

// ---- haven-io (audit C1, security notes S1-S3): protection of the web interface and API ----
// The rules are in network/web_auth_logic (tested on the PC); this part gathers what they need.
static constexpr char WEB_REQUEST_HEADER[] = "X-Haven-Request";

// Browsers always send Origin on a WebSocket: it must be this board's own address.
static bool isSameOriginWebSocket(AsyncWebServerRequest *request) {
  const AsyncWebHeader *origin = request->getHeader("Origin");
  if (origin == nullptr) return true;  // not a browser (script, Home Assistant...)
  std::string value = origin->value().c_str();
  const size_t scheme = value.find("://");
  if (scheme != std::string::npos) value = value.substr(scheme + 3);
  return webauth::hostWithoutPort(value) == webauth::hostWithoutPort(request->host().c_str());
}

static webauth::RequestFacts requestFacts(AsyncWebServerRequest *request) {
  webauth::RequestFacts facts;
  facts.url = request->url().c_str();
  facts.setupPortal = isSetupPortalRequest(request);
  facts.changes = request->method() != HTTP_GET && request->method() != HTTP_HEAD;
  facts.hostLocal = webauth::isLocalHost(request->host().c_str());
  facts.passwordSet = webPasswordSet();
  facts.guest = !facts.setupPortal && s_guestEnabled && isGuestUrl(facts.url.c_str()) &&
                isHomeNetworkRequest(request);
  facts.requestHeader = request->hasHeader(WEB_REQUEST_HEADER);
  facts.sameOrigin = facts.url != "/ws" || isSameOriginWebSocket(request);
  return facts;
}

// haven-io (security note S3): the board checks the Digest login itself. The library checked
// only the answer, never the nonce, the counter or the path: one captured request could be
// sent again forever, for any address. Nonces and counters are used only by the web task.
static webauth::DigestNonces s_nonces;

enum class Login { Ok, Refused, Stale };

// consume = false: an upload callback only looks; the middleware then uses the counter.
static Login checkLogin(AsyncWebServerRequest *request, bool consume) {
  const AsyncWebHeader *header = request->getHeader("Authorization");
  webauth::DigestFields fields;
  if (header == nullptr || !webauth::parseDigestHeader(header->value().c_str(), fields)) return Login::Refused;
  if (fields.username != WEB_USERNAME || fields.realm != DEVICE_HOSTNAME ||
      !webauth::digestUriMatches(fields.uri, request->url().c_str())) {
    return Login::Refused;
  }
  const std::string password = currentWebPassword();
  const String value = header->value();
  if (password.empty() ||
      !checkDigestAuthentication(value.c_str() + 7, request->methodToString(), WEB_USERNAME, password.c_str(),
                                 DEVICE_HOSTNAME, false, fields.nonce.c_str(), nullptr, nullptr)) {
    return Login::Refused;
  }
  const uint32_t now = millis();
  const auto counter = consume ? s_nonces.use(fields.nonce, fields.nc, now) : s_nonces.peek(fields.nonce, fields.nc, now);
  if (counter == webauth::DigestNonces::Result::Stale) return Login::Stale;
  return counter == webauth::DigestNonces::Result::Ok ? Login::Ok : Login::Refused;
}

// 401 with a new nonce. stale: the password was right but the nonce is too old, so the
// browser tries again with the new one without asking.
static void askLogin(AsyncWebServerRequest *request, bool stale) {
  uint8_t random[16];
  esp_fill_random(random, sizeof(random));
  const std::string nonce = bytesToHexString(random, sizeof(random));
  s_nonces.issue(nonce, millis());
  std::string challenge = std::string("Digest realm=\"") + DEVICE_HOSTNAME + "\", qop=\"auth\", algorithm=MD5, nonce=\"" +
                          nonce + "\"";
  if (stale) challenge += ", stale=true";
  AsyncWebServerResponse *response = request->beginResponse(401, "text/plain", "Unauthorized");
  response->addHeader("WWW-Authenticate", challenge.c_str());
  request->send(response);
}

static webauth::Verdict checkRequest(AsyncWebServerRequest *request, bool consume, Login &login) {
  webauth::RequestFacts facts = requestFacts(request);
  login = Login::Refused;
  if (webauth::needsPassword(facts)) {
    login = checkLogin(request, consume);
    facts.passwordOk = login == Login::Ok;
  }
  return webauth::check(facts);
}

// haven-io (security note S1): ESPAsyncWebServer runs the middleware once the whole body is
// received, but calls the upload callbacks part by part while it arrives. Each upload checks
// the request itself at its first part, with the same rules, and ignores the rest if refused
// (before: a file system image could be written with no password from the network).
static bool uploadAllowed(AsyncWebServerRequest *request) {
  Login login;
  if (checkRequest(request, false, login) == webauth::Verdict::Allow) return true;
  logWarning("Upload to %s refused", request->url().c_str());
  return false;
}

static void securityGuard(AsyncWebServerRequest *request, ArMiddlewareNext next) {
  Login login;
  switch (checkRequest(request, true, login)) {
    case webauth::Verdict::Allow:
      next();
      return;
    case webauth::Verdict::BadPath:
      request->send(400, "text/plain", "Bad request");
      return;
    case webauth::Verdict::UnknownHost:
      request->send(403, "application/json", "{\"success\":false,\"message\":\"Unknown host name\"}");
      return;
    case webauth::Verdict::NeedPassword:
      askLogin(request, login == Login::Stale);
      return;
    case webauth::Verdict::MissingHeader:
      request->send(403, "application/json", "{\"success\":false,\"message\":\"Missing X-Haven-Request header\"}");
      return;
    case webauth::Verdict::Forbidden:
      request->send(403, "text/plain", "Forbidden");
      return;
  }
}

void handleApiSecurityGet(AsyncWebServerRequest *request, JsonObject &root) {
  root["user"] = WEB_USERNAME;
  root["passwordSet"] = webPasswordSet();
}

void handleApiSecuritySet(AsyncWebServerRequest *request, JsonObject &doc, JsonObject &root) {
  // haven-io (security note S3): a password already set is changed or removed only with the
  // current one (a login taken from another request is not enough).
  const std::string current = doc["currentPassword"] | "";
  if (webPasswordSet() && current != currentWebPassword()) {
    request->send(403, "application/json", "{\"success\":false,\"message\":\"Current web password is wrong\"}");
    return;
  }
  const std::string password = doc["password"] | "";
  if (!setWebPassword(password)) {
    request->send(400, "application/json", "{\"success\":false,\"message\":\"Web password: 8 to 64 characters\"}");
    return;
  }
  root["success"] = true;
  root["message"] = password.empty() ? "Web password removed" : "Web password saved";
  root["passwordSet"] = !password.empty();
}

void setupWebServer() {
  logInfo("Initializing HTTP server ...");
  loadWebPassword();
  loadGuestAccess();
  server.addMiddleware(setupPortalGuard);
  server.addMiddleware(securityGuard);

  // Serve static files from /web_interface_data
  // Ensure this path matches where your platformio.ini places data files
  // or how you upload them (e.g., SPIFFS, LittleFS).
  // The path "/" serves index.html from the data directory.
  // haven-io: the interface is shipped compressed (index.html.gz): the server sends the .gz as is.
  if (!fileExists("/web_interface_data/index.html") &&
      !fileExists("/web_interface_data/index.html.gz")) {
    logWarning("/web_interface_data/index.html(.gz) not found");
  }

  // API Endpoints
  server.on("/api/info", HTTP_GET, jsonGet(handleApiInfo));
  server.on("/api/devices", HTTP_GET, jsonGet(handleApiDevices));
  server.on("/api/remotes", HTTP_GET, jsonGet(handleApiRemotes));
  server.on("/api/logs", HTTP_GET, jsonGet(handleApiLogs));
  server.on("/api/lastaddr", HTTP_GET, jsonGet(handleApiLastAddr));
  server.on("/api/wifi-scan", HTTP_GET, jsonGet(handleApiWifiScan));
  server.on("/api/wifi", HTTP_GET, jsonGet(handleApiWifiGet));
  server.on("/api/network", HTTP_GET, jsonGet(handleApiNetworkGet));
  server.on("/api/fallback", HTTP_GET, jsonGet(handleApiFallbackGet));
#if defined(SSD1306_DISPLAY)
  server.on("/api/display", HTTP_GET, jsonGet(handleApiDisplayGet));
  server.on("/api/power", HTTP_GET, jsonGet(handleApiPowerGet));
#endif
#if defined(SYSLOG)
  server.on("/api/syslog", HTTP_GET, jsonGet(handleApiSyslogGet));
#endif
#if defined(MQTT)
  server.on("/api/mqtt", HTTP_GET, jsonGet(handleApiMqttGet));
#endif
  server.on("/api/command", HTTP_POST, jsonPost(handleApiCommand));
  server.on("/api/action", HTTP_POST, jsonPost(handleApiAction));
  server.on("/api/wifi", HTTP_POST, jsonPost(handleApiWifiSet));
  server.on("/api/network", HTTP_POST, jsonPost(handleApiNetworkSet));
  server.on("/api/fallback", HTTP_POST, jsonPost(handleApiFallbackSet));
#if defined(SSD1306_DISPLAY)
  // Before "/api/display": that route would also take "/api/display/page".
  server.on("/api/display/page", HTTP_POST, jsonPost(handleApiDisplayPage));
  server.on("/api/display", HTTP_POST, jsonPost(handleApiDisplaySet));
  server.on("/api/power", HTTP_POST, jsonPost(handleApiPowerSet));
#endif
#if defined(MQTT)
  server.on("/api/mqtt", HTTP_POST, jsonPost(handleApiMqttSet));
#endif
#if defined(SYSLOG)
  server.on("/api/syslog/test", HTTP_POST, jsonPost(handleApiSyslogTest));
  server.on("/api/syslog", HTTP_POST, jsonPost(handleApiSyslogSet));
#endif
  // Before /api/guest: a route also answers the addresses under it ("/api/guest/...").
  server.on("/api/guest/devices", HTTP_GET, jsonGet(handleApiGuestDevices));
  server.on("/api/guest/action", HTTP_POST, jsonPost(handleApiGuestAction));
  server.on("/api/guest", HTTP_GET, jsonGet(handleApiGuestGet));
  server.on("/api/guest", HTTP_POST, jsonPost(handleApiGuestSet));
  server.on("/api/security", HTTP_GET, jsonGet(handleApiSecurityGet));
  server.on("/api/security", HTTP_POST, jsonPost(handleApiSecuritySet));
  server.on("/api/reboot", HTTP_POST, handleApiReboot);
  server.on("/api/firmware", HTTP_POST, handleFirmwareUpdate,
            handleFirmwareUpload);
  server.on("/api/filesystem", HTTP_POST, handleFilesystemUpdate,
            handleFilesystemUpload);
  server.on("/api/download/devices", HTTP_GET, handleDownloadDevices);
  server.on("/api/download/remotes", HTTP_GET, handleDownloadRemotes);
  server.on("/api/upload/devices", HTTP_POST, handleUploadDevicesDone,
            handleUploadDevicesFile);
  server.on("/api/upload/remotes", HTTP_POST, handleUploadRemotesDone,
            handleUploadRemotesFile);

  ws.onEvent(onWsEvent);
  server.addHandler(&ws);
  startWsSendTask();

  // haven-io: the main page is never cached, so that the browser
  // shows the new interface after an update (from djbenbe, commit 4a0f955).
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    // Opened by its .gz name: asking for index.html first made the file system print a false error.
    auto *response = request->beginResponse(LittleFS, "/web_interface_data/index.html.gz", "text/html");
    response->addHeader("Content-Encoding", "gzip");
    response->addHeader("Cache-Control", "no-store, max-age=0, must-revalidate");
    request->send(response);
  });

  auto &staticHandler =
      server.serveStatic("/", LittleFS, "/web_interface_data/");
  staticHandler.setDefaultFile("index.html");
  staticHandler.setFilter([](AsyncWebServerRequest *request) {
    return !request->url().startsWith("/api");
  });

  server.onNotFound([](AsyncWebServerRequest *request) {
    request->send(404, "text/plain", "Not found");
  });

  server.begin();
  logInfo("HTTP server started");
}

void loopWebServer() {
  // haven-io: cleaning up continuously blocked the network task and froze the interface
  // after a long uptime. Once per second is enough
  // (from djbenbe/miopen.io, commit 97979be).
  static uint32_t lastCleanupMs = 0;
  const uint32_t nowMs = millis();
  if (nowMs - lastCleanupMs >= 1000) {
    lastCleanupMs = nowMs;
    ws.cleanupClients(4);
  }
}

#endif // defined(WEBSERVER)
