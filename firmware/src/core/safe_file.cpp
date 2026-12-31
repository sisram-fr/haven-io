// haven-io: files written or replaced without losing the old content (see safe_file.h).
#include "core/safe_file.h"

#include <LittleFS.h>
#include "core/file_system.h"
#include "core/log_buffer.h"

bool writeFileSafely(const char *path, const std::string &content) {
    const std::string temp = std::string(path) + ".tmp";
    const std::string backup = std::string(path) + ".bak";
    removeFile(temp.c_str());
    fs::File f = LittleFS.open(temp.c_str(), "w");
    if (!f) {
        logError("%s: cannot open %s", path, temp.c_str());
        return false;
    }
    const size_t written = f.write(reinterpret_cast<const uint8_t *>(content.data()), content.size());
    f.close();
    if (written != content.size()) {
        removeFile(temp.c_str());
        logError("%s: not written (memory full?)", path);
        return false;
    }
    removeFile(backup.c_str());
    if (fileExists(path) && !LittleFS.rename(path, backup.c_str())) {
        removeFile(temp.c_str());
        logError("%s: old file not kept, nothing changed", path);
        return false;
    }
    if (!LittleFS.rename(temp.c_str(), path)) {
        removeFile(temp.c_str());
        if (fileExists(backup.c_str())) LittleFS.rename(backup.c_str(), path);
        logError("%s: not replaced, old file kept", path);
        return false;
    }
    removeFile(backup.c_str());
    return true;
}

bool replaceFileChecked(const char *path, const char *newFile, const std::function<bool()> &reload) {
    // ".old", not ".bak": reload() may save the file again (writeFileSafely uses ".bak").
    const std::string old = std::string(path) + ".old";
    removeFile(old.c_str());
    const bool hadFile = fileExists(path);
    if (hadFile && !LittleFS.rename(path, old.c_str())) {
        removeFile(newFile);
        logError("%s: old file not kept, nothing changed", path);
        return false;
    }
    if (!LittleFS.rename(newFile, path)) {
        removeFile(newFile);
        if (hadFile) LittleFS.rename(old.c_str(), path);
        logError("%s: not replaced, old file kept", path);
        return false;
    }
    if (reload()) {
        removeFile(old.c_str());
        return true;
    }
    logWarning("%s: new file refused, old file put back", path);
    removeFile(path);
    if (hadFile) LittleFS.rename(old.c_str(), path);
    reload();
    return false;
}
