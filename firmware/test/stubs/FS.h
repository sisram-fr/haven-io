// haven-io: fake file system for the unit tests: files kept in memory (fs::g_files),
// renamed and removed like on the board.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace fs {
    inline std::map<std::string, std::string> g_files;  // path -> content
    inline bool g_shortWrites = false;  // a test can make a write stop short (memory full)

    // Enough of an Arduino File for ArduinoJson (read / readBytes / write).
    class File {
    public:
        File() = default;
        File(const std::string &path, bool write) : path_(path), valid_(true) {
            if (write) g_files[path].clear();
        }
        explicit operator bool() const { return valid_; }
        int read() {
            const std::string &data = g_files[path_];
            return pos_ < data.size() ? static_cast<unsigned char>(data[pos_++]) : -1;
        }
        size_t readBytes(char *buffer, size_t length) {
            size_t n = 0;
            for (int c; n < length && (c = read()) >= 0;) buffer[n++] = static_cast<char>(c);
            return n;
        }
        size_t write(uint8_t c) { g_files[path_] += static_cast<char>(c); return 1; }
        size_t write(const uint8_t *data, size_t length) {
            if (g_shortWrites) length /= 2;
            g_files[path_].append(reinterpret_cast<const char *>(data), length);
            return length;
        }
        void close() { valid_ = false; }
    private:
        std::string path_;
        bool valid_ = false;
        size_t pos_ = 0;
    };

    class FakeFS {
    public:
        bool failWrites = false;  // a test can make writing fail (full or broken memory)
        File open(const char *path, const char *mode, bool create = false) {
            const bool write = mode[0] == 'w';
            if (write ? failWrites : (!create && !exists(path))) return File();
            return File(path, write);
        }
        bool exists(const char *path) const { return g_files.count(path) != 0; }
        bool failRenames = false;     // a test can make renaming fail
        std::string failRenameFrom;   // ... or only renaming this file
        bool rename(const char *from, const char *to) {
            auto it = g_files.find(from);
            if (failRenames || failRenameFrom == from || it == g_files.end()) return false;
            const std::string content = it->second;
            g_files.erase(it);
            g_files[to] = content;
            return true;
        }
        bool remove(const char *path) { return g_files.erase(path) != 0; }
    };
}
