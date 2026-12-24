// haven-io: minimal Arduino.h for the unit tests.
#pragma once
#include <stdio.h>
#include <stdarg.h>
struct FakeSerial {
    int printf(const char *, ...) { return 0; }  // messages ignored during the tests
};
inline FakeSerial Serial;
