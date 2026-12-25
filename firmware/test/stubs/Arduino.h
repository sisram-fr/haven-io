// haven-io: minimal Arduino.h for the unit tests.
// Modified by sqidram (2026) for Haven-io (audit, architecture): String, used by core/log_buffer.h.
#pragma once
#include <stdio.h>
#include <stdarg.h>
#include <string>
using String = std::string;  // enough for the declarations of core/log_buffer.h
struct FakeSerial {
    int printf(const char *, ...) { return 0; }  // messages ignored during the tests
};
inline FakeSerial Serial;
