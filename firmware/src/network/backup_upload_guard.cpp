// haven-io: one backup upload at a time (see backup_upload_guard.h).
#include "network/backup_upload_guard.h"

bool BackupUploadGuard::begin(const void *request, uint32_t nowMs) {
    if (writer_ && writer_ != request && nowMs - lastPartMs_ < timeoutMs_) {
        refused_ = request;
        return false;
    }
    writer_ = request;
    lastPartMs_ = nowMs;
    valid_ = nullptr;
    return true;
}

bool BackupUploadGuard::receiving(const void *request, uint32_t nowMs) {
    if (request != writer_) return false;
    lastPartMs_ = nowMs;
    return true;
}

void BackupUploadGuard::finish(const void *request, bool valid) {
    if (request != writer_) return;
    writer_ = nullptr;
    if (valid) valid_ = request;
}

BackupUploadGuard::Result BackupUploadGuard::take(const void *request) {
    if (refused_ == request) {
        refused_ = nullptr;
        return Result::Busy;
    }
    if (valid_ != request) return Result::Invalid;
    valid_ = nullptr;
    return Result::Ok;
}
