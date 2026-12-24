// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io : appareils découverts affichés dans le Journal (commande discovered) ; fichier réécrit au lieu d'être complété (JSON cassé) ; fonctions jamais utilisées retirées.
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

#ifndef IOHC_OBJECT_H
#define IOHC_OBJECT_H

#include <string>
#include "protocol/iohc_packet.h"
#include "protocol/iohc_crypto.h"

#define MAX_MANUFACTURER    13

namespace IOHC {

    struct iohcObject_t {
        address     node;
        uint8_t     actuator[2];
        uint8_t     flags;
        uint8_t     io_manufacturer;
        address     backbone;
    };

    /// Appareil qui a répondu à une découverte (trame 0x2B).
    class iohcObject {
        public:
            iohcObject(const address node, const address backbone, const uint8_t actuator[2], uint8_t manufacturer, uint8_t flags);
            explicit iohcObject(std::string serialized);

            std::string serialize() const;
            std::string describe() const;   // une ligne lisible pour le Journal

        private:
            iohcObject_t object{};
    };
}
#endif
