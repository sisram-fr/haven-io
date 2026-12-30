// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
#include "network/guest_access.h"

#include <algorithm>
#include <cctype>

static constexpr size_t DEVICE_ID_LEN = 6;  // 3-byte io-homecontrol address, in hexadecimal

static bool isDeviceId(const std::string &id) {
    return id.size() == DEVICE_ID_LEN &&
           std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

std::vector<std::string> parseGuestDevices(const std::string &list) {
    std::vector<std::string> ids;
    size_t start = 0;
    while (start <= list.size()) {
        size_t end = list.find(',', start);
        if (end == std::string::npos) end = list.size();
        std::string id = list.substr(start, end - start);
        std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (isDeviceId(id) && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        start = end + 1;
    }
    return ids;
}

std::string joinGuestDevices(const std::vector<std::string> &ids) {
    std::string list;
    for (const auto &id : ids) {
        if (!list.empty()) list += ',';
        list += id;
    }
    return list;
}

bool isSameSubnet(uint32_t client, uint32_t board, uint32_t mask) {
    return mask != 0 && board != 0 && client != 0 && (client & mask) == (board & mask);
}

bool isGuestUrl(const std::string &url) {
    // "..": "/a/../../1W.json" would open the device keys (the server has already decoded "%2e").
    if (url.find("..") != std::string::npos || url.find('\\') != std::string::npos) return false;
    return url == "/guest.html" || url.rfind("/a/", 0) == 0 || url == "/api/guest/devices" ||
           url == "/api/guest/action";
}
