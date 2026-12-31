// haven-io (security notes F2, F5b, F5c): files written or replaced so that a power cut or a
// wrong file never loses the old content. Used for 1W.json, RemoteMap.json and sysTable.json.
// Only the file system: tested on the PC (fake file system in memory).
#ifndef SAFE_FILE_H
#define SAFE_FILE_H

#include <functional>
#include <string>

// Writes the whole file: the content goes to <path>.tmp, the old file is kept as <path>.bak
// until the new one is in place (and put back if the replacement fails).
bool writeFileSafely(const char *path, const std::string &content);

// Puts an already written file (a checked upload) in place of path. reload() then reads path:
// when it refuses the new content, the old file is put back, reload() runs again on it, and the
// result is false. newFile is always gone afterwards.
bool replaceFileChecked(const char *path, const char *newFile, const std::function<bool()> &reload);

#endif  // SAFE_FILE_H
