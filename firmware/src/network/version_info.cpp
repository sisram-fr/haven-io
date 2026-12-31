// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: version check removed on boards without OTA (NO_UPDATE_CHECK). GitHub certificate moved to certs/. Note for cppcheck. Embedded certificate name follows its path from the root.
// Modified by sqidram (2026) for Haven-io (audit, quality): helpers only built with the update check, user agent from DEVICE_HOSTNAME.
// Modified by sqidram (2026) for Haven-io (audit, architecture): messages through the log API.
// Modified by sqidram (2026) for Haven-io: trusts the Let's Encrypt roots too; checks only once the clock is set and with enough free memory (logged); boards without OTA leave the check to the web page (UPDATE_CHECK_IN_BROWSER).
// Modified by sqidram (2026) for Haven-io: check back on every board (also the LilyGo, updated over USB) and for dev builds; versions compared by number; a failed check is retried after 15 minutes.
#include "network/version_info.h"
#include "core/log_buffer.h"

#include "core/firmware_version.h"
#include "user_config.h"
#include "network/wifi_connection.h"

#include <ArduinoJson.h>

namespace {

// The releases page, shown until a check gives the latest release's own page.
std::string releasesPage() {
  if (github_release_owner.empty() || github_release_repo.empty()) return {};
  return "https://github.com/" + github_release_owner + "/" + github_release_repo + "/releases";
}

} // namespace

#ifdef UPDATE_CHECK_IN_BROWSER
// haven-io: boards without OTA (LilyGo) never reach GitHub themselves. An HTTPS request needs
// about 60 KB of memory while it runs: more than these boards can spare (they restarted for lack
// of memory). The web page asks GitHub and compares the versions (versionCheckBy, releaseRepo).

void initVersionInfo() {}

VersionInfoSnapshot getVersionInfo() {
  return {firmwareVersion(), {}, releasesPage(), "Checked by the web page", isDevVersion(firmwareVersion()),
          false, false, false};
}

#else

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <functional>

#if defined(MQTT)
#include "network/mqtt.h"
#endif

extern "C" {
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
}

namespace {

constexpr uint32_t VERSION_CHECK_INTERVAL_MS = 24UL * 60UL * 60UL * 1000UL;
constexpr uint32_t VERSION_CHECK_RETRY_MS = 30000UL;        // Wi-Fi not connected yet
constexpr uint32_t VERSION_CHECK_FAILED_RETRY_MS = 15UL * 60UL * 1000UL;
// haven-io: an HTTPS request needs about 40 KB of memory while it runs, the largest part being
// one 16 KB receive buffer. With less free memory, the check is put off (retried after
// VERSION_CHECK_FAILED_RETRY_MS) so that the other tasks (screen, web, MQTT) still find memory.
constexpr size_t VERSION_CHECK_MIN_FREE_HEAP = 60UL * 1024UL;
constexpr size_t VERSION_CHECK_MIN_FREE_BLOCK = 24UL * 1024UL;
constexpr char GITHUB_RELEASE_URL_PREFIX[] =
    "https://api.github.com/repos/";

struct VersionInfoState {
  std::string version = firmwareVersion();
  std::string latestVersion;
  std::string releaseUrl;
  std::string error;
  bool currentIsDev = isDevVersion(version.c_str());
  bool checkCompleted = false;
  bool checkOk = false;
  bool updateAvailable = false;
  uint32_t lastCheckAtMs = 0;
};

SemaphoreHandle_t s_versionInfoMutex = nullptr;
TaskHandle_t s_versionInfoTask = nullptr;
VersionInfoState s_versionInfoState;
std::string s_globalCaPem;

// See certs/github-ca.md for how to refresh and validate this pinned CA.
// The name comes from the embedded file's path (board_build.embed_txtfiles = firmware/certs/github-ca.pem).
extern const uint8_t _binary_firmware_certs_github_ca_pem_start[] asm("_binary_firmware_certs_github_ca_pem_start");
extern const uint8_t _binary_firmware_certs_github_ca_pem_end[] asm("_binary_firmware_certs_github_ca_pem_end");

std::string normalizeVersion(const std::string &version) {
  if (version.size() > 1 && (version[0] == 'v' || version[0] == 'V')) {
    return version.substr(1);
  }
  return version;
}

VersionInfoSnapshot snapshotLocked() {
  return {
      s_versionInfoState.version,
      s_versionInfoState.latestVersion,
      s_versionInfoState.releaseUrl,
      s_versionInfoState.error,
      s_versionInfoState.currentIsDev,
      s_versionInfoState.checkCompleted,
      s_versionInfoState.checkOk,
      s_versionInfoState.updateAvailable,
  };
}

VersionInfoSnapshot snapshot() {
  if (!s_versionInfoMutex) {
    return {firmwareVersion(), {}, {}, {}, isDevVersion(firmwareVersion()),
            false, false, false};
  }

  xSemaphoreTake(s_versionInfoMutex, portMAX_DELAY);
  VersionInfoSnapshot result = snapshotLocked();
  xSemaphoreGive(s_versionInfoMutex);
  return result;
}

std::string buildReleaseApiUrl() {
  if (github_release_owner.empty() || github_release_repo.empty()) {
    return {};
  }

  return std::string(GITHUB_RELEASE_URL_PREFIX) + github_release_owner + "/" +
         github_release_repo + "/releases/latest";
}


void updateState(const std::function<void(VersionInfoState &)> &updater) {
  if (!s_versionInfoMutex) {
    return;
  }

  xSemaphoreTake(s_versionInfoMutex, portMAX_DELAY);
  updater(s_versionInfoState);
  xSemaphoreGive(s_versionInfoMutex);
}

void publishVersionInfoUpdate() {
#if defined(MQTT)
  publishVersionInfo();
#endif

  const auto versionInfo = getVersionInfo();
  logInfo("Firmware update check: latest=%s update=%s ok=%s error=%s",
      versionInfo.latestVersion.c_str(),
      versionInfo.updateAvailable ? "true" : "false",
      versionInfo.checkOk ? "true" : "false",
      versionInfo.error.c_str()
    );
}

const char *githubCaPem() {
  const auto *bundleStart = _binary_firmware_certs_github_ca_pem_start;
  const auto *bundleEnd = _binary_firmware_certs_github_ca_pem_end;
  // Start and end of the certificate are placed by the linker in the same block: the subtraction is correct.
  // cppcheck-suppress [comparePointers,subtractPointers]
  const auto bundleSize = static_cast<unsigned int>(bundleEnd - bundleStart);
  if (bundleSize == 0) {
    logError("Failed to locate embedded CA bundle");
    return nullptr;
  }

  if (s_globalCaPem.empty()) {
    // Keep a stable NUL-terminated copy for WiFiClientSecure::setCACert().
    s_globalCaPem.assign(reinterpret_cast<const char *>(bundleStart), bundleSize);
  }

  if (s_globalCaPem.empty()) {
    logError("Embedded CA bundle is empty");
    return nullptr;
  }

  if (s_globalCaPem.back() != '\0') {
    s_globalCaPem.push_back('\0');
  }

  return s_globalCaPem.c_str();
}

void checkLatestRelease() {
  const std::string url = buildReleaseApiUrl();
  const uint32_t now = millis();
  if (url.empty()) {
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = "GitHub release check not configured";
      state.lastCheckAtMs = now;
    });
    publishVersionInfoUpdate();
    return;
  }

  const char *caPem = githubCaPem();
  if (!caPem) {
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = "Failed to load GitHub root CA";
      state.lastCheckAtMs = now;
    });
    publishVersionInfoUpdate();
    return;
  }

  const size_t freeHeap = ESP.getFreeHeap();
  const size_t freeBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  if (freeHeap < VERSION_CHECK_MIN_FREE_HEAP || freeBlock < VERSION_CHECK_MIN_FREE_BLOCK) {
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = "Not enough free memory for the GitHub check, retried later";
      state.lastCheckAtMs = now;
    });
    logWarning("Update check put off: free memory %u bytes, largest block %u", static_cast<unsigned>(freeHeap),
               static_cast<unsigned>(freeBlock));
    publishVersionInfoUpdate();
    return;
  }
  logDebug("Update check: free memory %u bytes, largest block %u", static_cast<unsigned>(freeHeap),
           static_cast<unsigned>(freeBlock));

  WiFiClientSecure client;
  client.setTimeout(15000);
  client.setCACert(caPem);

  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(15000);
  http.setUserAgent(DEVICE_HOSTNAME);  // haven-io: the project name (before: "iohomecontrol")
  if (!http.begin(client, url.c_str())) {
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = "Failed to initialize GitHub request";
      state.lastCheckAtMs = now;
    });
    publishVersionInfoUpdate();
    return;
  }

  http.addHeader("Accept", "application/vnd.github+json");
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    // 404: the repository has no published release yet.
    const std::string requestErrorText = code == HTTP_CODE_NOT_FOUND
        ? std::string("No release published yet on GitHub")
        : code > 0
        ? std::string("GitHub API returned HTTP ") + std::to_string(code)
        : std::string("GitHub request failed: ") + http.errorToString(code).c_str();
    http.end();
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = requestErrorText;
      state.lastCheckAtMs = now;
    });
    publishVersionInfoUpdate();
    return;
  }

  logDebug("Update check: free memory %u bytes during the request (lowest since start %u)",
           static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getMinFreeHeap()));

  JsonDocument filter;
  filter["tag_name"] = true;
  filter["html_url"] = true;

  JsonDocument doc;
  Stream &responseStream = http.getStream();
  const auto error = deserializeJson(doc, responseStream,
                                     DeserializationOption::Filter(filter));
  http.end();

  if (error != DeserializationError::Ok) {
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = std::string(("Failed to parse GitHub release response: ") + std::string(error.c_str()));
      state.lastCheckAtMs = now;
    });
    publishVersionInfoUpdate();
    return;
  }

  const char *latestVersionValue = doc["tag_name"] | "";
  const char *releaseUrlValue = doc["html_url"] | "";
  const std::string latestVersion = latestVersionValue;
  const std::string releaseUrl = releaseUrlValue;
  if (latestVersion.empty()) {
    updateState([&](VersionInfoState &state) {
      state.checkCompleted = true;
      state.checkOk = false;
      state.updateAvailable = false;
      state.error = "GitHub release response missing tag_name";
      state.lastCheckAtMs = now;
    });
    publishVersionInfoUpdate();
    return;
  }

  // Shown without the tag's "v", like the installed version (v0.1.0 -> 0.1.0).
  const std::string normalizedLatest = normalizeVersion(latestVersion);
  const bool updateAvailable = isNewerVersion(normalizedLatest.c_str(), firmwareVersion());

  updateState([&](VersionInfoState &state) {
    state.version = firmwareVersion();
    state.latestVersion = normalizedLatest;
    state.releaseUrl = releaseUrl;
    state.error.clear();
    state.currentIsDev = isDevVersion(firmwareVersion());
    state.checkCompleted = true;
    state.checkOk = true;
    state.updateAvailable = updateAvailable;
    state.lastCheckAtMs = now;
  });

  logInfo("Version check: current=%s latest=%s update=%s",
                firmwareVersion(), normalizedLatest.c_str(),
                updateAvailable ? "yes" : "no");
  publishVersionInfoUpdate();
}

void versionInfoTask(void * /*arg*/) {
  while (true) {
    uint32_t waitMs = VERSION_CHECK_RETRY_MS;
    const uint32_t now = millis();

    bool shouldCheck = false;
    // haven-io: wait for the clock too. Before it is set (1970), every certificate looks invalid:
    // the check failed, and trying every root with a large one (RSA 4096) used up the memory.
    if (s_versionInfoMutex && WiFi.status() == WL_CONNECTED && logClockNow() != 0) {
      xSemaphoreTake(s_versionInfoMutex, portMAX_DELAY);
      // haven-io: a failed check (network not ready yet, GitHub unreachable) is tried again
      // after 15 minutes, not 24 hours.
      const uint32_t interval = s_versionInfoState.checkOk ? VERSION_CHECK_INTERVAL_MS
                                                           : VERSION_CHECK_FAILED_RETRY_MS;
      const uint32_t since = static_cast<uint32_t>(now - s_versionInfoState.lastCheckAtMs);
      shouldCheck = !s_versionInfoState.checkCompleted || since >= interval;
      if (!shouldCheck) waitMs = interval - since;
      xSemaphoreGive(s_versionInfoMutex);
    }

    if (shouldCheck) {
      checkLatestRelease();
      continue;  // the next wait is computed from the result
    }

    vTaskDelay(pdMS_TO_TICKS(std::max<uint32_t>(1000UL, waitMs)));
  }
}

} // namespace

void initVersionInfo() {
  if (s_versionInfoTask) {
    return;
  }

  // Link shown until a check succeeds (then: the latest release's own page).
  s_versionInfoState.releaseUrl = releasesPage();

  // haven-io: every board and every build checks (dev builds too, so that Home Assistant
  // shows the latest release). The LilyGo boards have no OTA: they are updated over USB.
  s_versionInfoMutex = xSemaphoreCreateMutex();
  if (!s_versionInfoMutex) {
    logError("Failed to create version info mutex");
    return;
  }

  if (xTaskCreatePinnedToCore(versionInfoTask, "versionInfo", 8192, nullptr, 1,
                              &s_versionInfoTask, tskNO_AFFINITY) != pdPASS) {
    logError("Failed to create version info task");
    vSemaphoreDelete(s_versionInfoMutex);
    s_versionInfoMutex = nullptr;
    s_versionInfoTask = nullptr;
  }
}

VersionInfoSnapshot getVersionInfo() { return snapshot(); }

#endif // UPDATE_CHECK_IN_BROWSER

void appendVersionInfo(JsonObject &root) {
  const VersionInfoSnapshot info = getVersionInfo();
  root["version"] = info.version;
  root["latest_version"] = info.latestVersion;
  root["release_url"] = info.releaseUrl;
  root["version_check_error"] = info.error;
  root["current_is_dev"] = info.currentIsDev;
  root["version_check_completed"] = info.checkCompleted;
  root["version_check_ok"] = info.checkOk;
  root["update_available"] = info.updateAvailable;
#ifdef UPDATE_CHECK_IN_BROWSER
  root["versionCheckBy"] = "browser";
#else
  root["versionCheckBy"] = "board";
#endif
  // The web page asks GitHub too, on every board (the board's own check feeds Home Assistant).
  if (!github_release_owner.empty() && !github_release_repo.empty()) {
    root["releaseRepo"] = github_release_owner + "/" + github_release_repo;
  }
}
