// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : formats printf corrigés, contrôle du numéro de fabricant.
// Modifié par sqidram (2026) pour Haven-io : corrections et nettoyage ; lecture d'un objet enregistré protégée contre un texte trop long.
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

#include <cstring>
#include <cstdio>
#include "devices/iohc_object.h"

#include <utility>

namespace IOHC {
    static const char *const kManufacturers[MAX_MANUFACTURER] = {
        "VELUX", "Somfy", "Honeywell", "Hörmann", "ASSA ABLOY", "Niko", "WINDOW MASTER", "Renson", "CIAT",
        "Secuyou", "OVERKIZ", "Atlantic Group", "Other"
    };

    iohcObject::iohcObject(const address node, const address backbone, const uint8_t actuator[2], uint8_t manufacturer, uint8_t flags) {
        memcpy(object.node, node, sizeof(object.node));
        memcpy(object.backbone, backbone, sizeof(object.backbone));
        memcpy(object.actuator, actuator, sizeof(object.actuator));
        object.flags = flags;
        object.io_manufacturer = manufacturer;
    }

    iohcObject::iohcObject(std::string serialized) {
        uint8_t eval[sizeof(object)] = {};

        // Texte trop long (fichier abîmé) : on le coupe pour ne pas écrire après la fin de eval.
        if (serialized.size() > 2 * sizeof(object))
            serialized.resize(2 * sizeof(object));
        hexStringToBytes(std::move(serialized), eval);
        memcpy(&object, eval, sizeof(object));
    }

    std::string iohcObject::serialize() const {
        return bytesToHexString(object.node, sizeof(iohcObject_t));
    }

    std::string iohcObject::describe() const {
        const unsigned type = ((object.actuator[0] << 8) + object.actuator[1]) >> 6;
        const unsigned subType = object.actuator[1] & 0x3f;
        // Fabricant 0 (trame abîmée) : « Other », sans lire avant le début du tableau.
        const unsigned m = object.io_manufacturer;
        const char *manufacturer = (m >= 1 && m <= MAX_MANUFACTURER) ? kManufacturers[m - 1] : kManufacturers[MAX_MANUFACTURER - 1];
        char line[128];
        snprintf(line, sizeof(line), "%02x%02x%02x: %s, type %u/%u, backbone %02x%02x%02x, lp %d io %d rf %d ta %dms",
                 object.node[0], object.node[1], object.node[2], manufacturer, type, subType,
                 object.backbone[0], object.backbone[1], object.backbone[2],
                 object.flags & 0x03 ? 1 : 0, object.flags & 0x04 ? 1 : 0, object.flags & 0x08 ? 1 : 0,
                 5 << (object.flags >> 6));
        return line;
    }
}
