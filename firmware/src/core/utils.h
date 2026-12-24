// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : vieux code en commentaire retiré.
// Modifié par sqidram (2026) pour Haven-io : tables et fonctions jamais utilisées retirées (sCommandId, sAceiLevel, sOriginator, bytesToStr, get_address_class).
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

#ifndef IOHC_UTILS_H
#define IOHC_UTILS_H

#include <unordered_map>
/* Various Part*/
#include "protocol/iohc_packet.h"
#include <iostream>
#include <sstream>
#include <iomanip>

namespace IOHC {
#define to_hex_str(hex_val) (static_cast<std::stringstream const&>(std::stringstream() << std::hex << static_cast<int>(hex_val))).str()

inline std::string bitrow_to_hex_string(const uint8_t* bitrow, unsigned bit_len) {
        // Vérifier si bitrow est vide ou si bit_len est égal à 0
    std::stringstream ss;
    ss << std::hex << std::setfill('0');

    for (unsigned i = 0; i < (8 * bit_len + 7) / 8; ++i) {
        ss << std::setw(2) << static_cast<unsigned>(bitrow[i]);
    }
    return ss.str();
    }


inline std::unordered_map<int, std::string> sDevicesType = {
{0b0000000000, "All"},
{0b0000000001, "Venetian blind"},
{0b0000000010, "Roller shutter"},
{0b0000000011, "Awning (External for windows)"},
{0b0000000100, "Window opener"},
{0b0000000101, "Garage opener"},
{0b0000000110, "Light"},
{0b0000000111, "Gate opener"},
{0b0000001000, "Rolling Door Opener"},
{0b0000001001, "Lock"},
{0b0000001010, "Blind"},
{0b0000001011, "Unk"},
{0b0000001100, "Beacon"},
{0b0000001101, "Dual Shutter"},
{0b0000001110, "Heating Temperature Interface"},
{0b0000001111, "On / Off Switch"},
{0b0000010000, "Horizontal Awning"},
{0b0000010001, "External Venetian Blind"},
{0b0000010010, "Louvre Blind"},
{0b0000010011, "Curtain track"},
{0b0000010100, "Ventilation Point"},
{0b0000010101, "Exterior heating"},
{0b0000010110, "Heat pump (Not currently supported)"},
{0b0000010111, "Intrusion alarm"},
{0b0000011000, "Swinging Shutter"}
};

}
#endif