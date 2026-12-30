// haven-io: one backup upload at a time (/api/upload/devices, /api/upload/remotes), and the
// checked file belongs to the request that sent it. Without any hardware: tested on the PC.
// A request is only compared by its address, never read.
#ifndef BACKUP_UPLOAD_GUARD_H
#define BACKUP_UPLOAD_GUARD_H

#include <stdint.h>

class BackupUploadGuard {
public:
    enum class Result { Ok, Busy, Invalid };

    explicit BackupUploadGuard(uint32_t timeoutMs) : timeoutMs_(timeoutMs) {}

    // First part of an upload: false when another one is running (this one is refused).
    // An upload that sent nothing for timeoutMs is forgotten.
    bool begin(const void *request, uint32_t nowMs);
    // True while this request writes the temporary file; notes the time of its last part.
    bool receiving(const void *request, uint32_t nowMs);
    // End of the upload, or dropped (valid = false: too big, not JSON).
    void finish(const void *request, bool valid);
    // Answer of the request, once: Ok = it may restore its file now.
    Result take(const void *request);

private:
    uint32_t timeoutMs_;
    const void *writer_ = nullptr;   // writing the temporary file
    uint32_t lastPartMs_ = 0;
    const void *valid_ = nullptr;    // its file was checked
    const void *refused_ = nullptr;  // refused: another one was running
};

#endif // BACKUP_UPLOAD_GUARD_H
