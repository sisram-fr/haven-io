// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: real version number (firmware/VERSION), "-dev" suffix for local builds.
#ifndef FIRMWARE_VERSION_H
#define FIRMWARE_VERSION_H

#include <cstdlib>
#include <cstring>

// Set by firmware/scripts/firmware_version.py for every PlatformIO build. The fallback is only
// seen by tools that read the code without building it (cppcheck).
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "0.0.0-dev"
#endif

inline constexpr const char* firmwareVersion() {
    return FIRMWARE_VERSION;
}

// A build that is not a published release ("0.1.0-dev").
inline bool isDevVersion(const char *version) {
    const size_t len = strlen(version);
    return len >= 4 && strcmp(version + len - 4, "-dev") == 0;
}

// Reads "1.2.3" into its 3 numbers (a leading "v" and a suffix such as "-dev" are allowed).
inline void parseVersionNumbers(const char *version, long numbers[3]) {
    if (*version == 'v' || *version == 'V') ++version;
    for (int i = 0; i < 3; ++i) {
        char *end = nullptr;
        numbers[i] = strtol(version, &end, 10);
        version = end;
        if (*version == '.') ++version;
    }
}

// True when `latest` is newer than `current`. A dev build is older than the release with the
// same number (0.1.0-dev < 0.1.0), and newer than the releases before it.
inline bool isNewerVersion(const char *latest, const char *current) {
    long a[3];
    long b[3];
    parseVersionNumbers(latest, a);
    parseVersionNumbers(current, b);
    for (int i = 0; i < 3; ++i) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return isDevVersion(current) && !isDevVersion(latest);
}

#endif // FIRMWARE_VERSION_H
