// Modifié par sqidram (2026) pour Haven-io : fichier renommé et rangé par thème (réorganisation du projet).
// Modifié par sqidram (2026) pour Haven-io (nettoyage) : vieux code en commentaire retiré.
// Modifié par sqidram (2026) pour Haven-io : adresse testée par scanMode (scanTarget) ; plus d'adresse en dur ;
//   discover2A, fake0, ack, pairMode et Other2W.json (jamais utilisés) retirés.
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

#ifndef OTHER_2W_DEVICE_H
#define OTHER_2W_DEVICE_H

#include <map>
#include <string>
#include <vector>
#include "devices/iohc_device.h"
#include "core/tokens.h"

namespace IOHC {
    /// Commandes d'essai pour les appareils 2W (découverte, nom, scan des commandes).
    enum class Other2WButton {
        discovery,
        getName,
        custom,
        custom60,
        discover28,
        checkCmd,
    };

    class iohcOtherDevice2W : public iohcDevice {
    public:
        static iohcOtherDevice2W *getInstance();
        ~iohcOtherDevice2W() override = default;

        address gateway{};    // adresse de la carte (iohcDevice::gatewayAddress)
        address scanTarget{}; // appareil testé par scanMode (donné dans la commande)

        Memorize memorizeOther2W; //2W only

        void cmd(Other2WButton cmd, Tokens *data);
        void initializeValid();
        void scanDump();
        std::map<uint8_t, int> mapValid;

        static void forgePacket(iohcPacket *packet, const std::vector<uint8_t> &vector, size_t typn);

    private:
        iohcOtherDevice2W();
        static iohcOtherDevice2W *_iohcOtherDevice2W;
    };
}
#endif
