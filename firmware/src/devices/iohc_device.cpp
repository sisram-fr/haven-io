// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io : adresse radio de la carte tirée de son adresse MAC ; isFake/isHome (jamais utilisés) retirés.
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

#include "devices/iohc_device.h"
#include <esp_mac.h>
#include <cstring>

namespace IOHC {
    void iohcDevice::gatewayAddress(address out) {
        uint8_t mac[6] = {};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        memcpy(out, mac + 3, 3);   // les 3 derniers octets : propres à la carte
        // Un premier octet à 0 désigne une adresse de groupe (diffusion) : on l'évite.
        if (out[0] == 0) out[0] = mac[2] ? mac[2] : 1;
    }
}
