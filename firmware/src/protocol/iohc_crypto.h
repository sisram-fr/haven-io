// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: CRC computation removed (never called: the SX1276 radio chip checks the CRC itself).
// Modified by sqidram (2026) for Haven-io (audit): hexStringToBytes takes the destination size.
/*
   Copyright (c) 2024. CRIDP https://github.com/cridp

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

           http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
 */

#ifndef CRYPTO_H
#define CRYPTO_H

#include "board_config.h"
#include <string>
#include <vector>
#include <tuple>

#if defined(ESP32)
    #include "mbedtls/aes.h"        // AES functions
#endif


// Converts "a1b2c3" into bytes. Writes at most maxBytes; returns the number of bytes
// written, or 0 if the text is empty, too long, of odd length or not hexadecimal.
size_t hexStringToBytes(const std::string &hexString, uint8_t *byteString, size_t maxBytes);
template <size_t N>
size_t hexStringToBytes(const std::string &hexString, uint8_t (&bytes)[N]) {
    return hexStringToBytes(hexString, bytes, N);
}
std::string bytesToHexString(const uint8_t *byteString, uint8_t len);

namespace iohcCrypto {
    void encrypt_1W_key(const uint8_t *node_address, uint8_t *key);
    void create_1W_hmac(uint8_t *hmac, const uint8_t *seq_number, uint8_t *controller_key, const std::vector<uint8_t>& frame_data);
}
#endif