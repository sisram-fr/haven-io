// haven-io : Arduino.h minimal pour les tests sur PC.
#pragma once
#include <stdio.h>
#include <stdarg.h>
struct FakeSerial {
    int printf(const char *, ...) { return 0; }  // messages ignorés pendant les tests
};
inline FakeSerial Serial;
