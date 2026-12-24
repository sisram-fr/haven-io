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

#ifndef IOHC_SYSTEMTABLE_H
#define IOHC_SYSTEMTABLE_H

#include <map>
#include <string>
#include "devices/iohc_object.h"

#define IOHC_SYS_TABLE  "/sysTable.json"

/*
    Table des appareils qui ont répondu à une découverte radio (trame 0x2B),
    gardée dans /sysTable.json. Commande « discovered » pour l'afficher.
*/
namespace IOHC {
    class iohcSystemTable {
        public:
            using Objects = std::map<std::string, iohcObject *>;

            static iohcSystemTable *getInstance();
            virtual ~iohcSystemTable();

            bool addObject(address node, address backbone, uint8_t actuator[2], uint8_t manufacturer, uint8_t flags);
            void dump() const;   // dans le Journal

        private:
            iohcSystemTable();
            bool load();
            bool save();
            void clear();

            static iohcSystemTable *_iohcSystemTable;
            Objects _objects;
    };
}
#endif
