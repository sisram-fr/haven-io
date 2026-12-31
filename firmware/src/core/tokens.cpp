// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: command line splitting, without std::stringstream (it brought ~170 KB of
// std::locale into the firmware).
#include "core/tokens.h"

void tokenize(const std::string &str, char delim, Tokens &out) {
    size_t start = 0;
    while (start < str.size()) {
        size_t end = str.find(delim, start);
        if (end == std::string::npos) end = str.size();
        if (end > start) out.emplace_back(str, start, end - start);
        start = end + 1;
    }
}
