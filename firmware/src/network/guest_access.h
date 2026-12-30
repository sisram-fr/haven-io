// Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
// haven-io: guest access helpers (list of allowed devices, home network check),
// without Arduino code so that they are unit tested.
#ifndef GUEST_ACCESS_H
#define GUEST_ACCESS_H

#include <cstdint>
#include <string>
#include <vector>

// Keeps the valid device addresses (6 hexadecimal characters), in lower case, without
// duplicates, in their first order. "a1b2c3,D4E5F6" -> {"a1b2c3", "d4e5f6"}.
std::vector<std::string> parseGuestDevices(const std::string &list);

// Opposite of parseGuestDevices: {"a1b2c3", "d4e5f6"} -> "a1b2c3,d4e5f6".
std::string joinGuestDevices(const std::vector<std::string> &ids);

// True when both addresses are in the same network (IPv4, same byte order for all three).
// A zero mask or address is never accepted: the board is not connected.
bool isSameSubnet(uint32_t client, uint32_t board, uint32_t mask);

// True for the only URLs a guest can open: the guest page, the interface files and the guest API.
// Never for a path that goes up a folder ("..") or uses a backslash.
bool isGuestUrl(const std::string &url);

#endif // GUEST_ACCESS_H
