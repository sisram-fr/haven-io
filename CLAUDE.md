# CLAUDE.md — Haven-io

## Langue
- **Toujours répondre en français**, simple et clair (phrases courtes, pas de jargon inutile).
- La documentation existe en anglais (**langue par défaut** du site) **et** en français : toute modification de page se fait dans les deux langues.
- **En anglais** : messages de commit, descriptions (dépôt GitHub, pull requests, versions publiées), `CHANGELOG.md`, et tout ce qui est listé dans « Langue des fichiers ».

## Le projet
- **Haven-io** (`haven-io`) : passerelle io-homecontrol (volets Somfy/Velux…) sur ESP32 + radio SX1276, pilotée par interface web et MQTT (découverte Home Assistant).
- Repris de `rspaargaren/iohomecontrol` (MiOpen.IO), lui-même basé sur cridp et Velocet. Dépôt : `sisram-fr/haven-io`.
- Projet **entièrement réorganisé et renommé** (décembre 2026) : plus de fusion automatique avec l'original, les correctifs se reportent à la main (table de correspondance dans `docs/*/modules/ROOT/pages/suivre-upstream.adoc`).
- Licence **Apache 2.0** : garder `LICENSE` et les en-têtes de copyright, ajouter une ligne « // Modified by sqidram (année) for Haven-io: … » (en anglais) en tête de chaque fichier de code modifié. Pas d'obligation de crédit dans l'interface.
- Le logo MiOpen.IO (CC BY-NC-ND) **ne doit pas** être réutilisé. Logos dans `web/src/components/Logo.jsx` : `HavenMark` (symbole du produit Haven-io : le symbole sqidram devenu maison) et `LogoMark` (symbole de la marque sqidram, pied de page) ; même symbole dans `docs/supplemental-ui/partials/header-content.hbs` et sur l'OLED (`havenLogo`).

## Langue des fichiers
- **Anglais par défaut** dans tout ce qui n'est pas de la documentation : en-têtes, commentaires du code, messages du firmware, GitHub Actions (noms d'étapes, commentaires), `platformio.ini`, commentaires de l'interface web. Commentaires propres au fork : `// haven-io: …`.
- Restent en français (et dans les autres langues) : la doc `docs/fr`, les README traduits, les traductions `web/src/i18n/*.js`, les textes français du thème de la doc.
- Doc : `start_page` = `en@haven-io::index.adoc` ; `docs/fr/antora.yml` a `prerelease: true` pour que l'anglais soit la version principale (Antora classerait « fr » avant « en »).

## Organisation du dépôt
```
platformio.ini     à la RACINE (VS Code, CLion, pio) ; src_dir/include_dir/test_dir/data_dir pointent vers firmware/
firmware/          code du firmware
  src/main.cpp
  src/radio/       iohc_radio, sx1276, sx1276_regs_fsk, sx1276_register_dump, ticker_us
  src/protocol/    iohc_packet, iohc_crypto, crypto_2w_utils, aes
  src/devices/     remote_1w (volets 1W ; ses règles : remote_1w_logic), cozy_2w, other_2w, iohc_device, iohc_object, remote_map, system_table, blind_position
  src/network/     wifi_connection (Wi-Fi, mDNS, portail maison), web_server (API /api/*, setupPortalGuard ; règles d'accès : web_auth_logic), fallback_settings (bornes du réseau de secours), mqtt (service MQTT : réglages, tâches, états), mqtt_connection (seul fichier qui connaît la bibliothèque espMqttClient), mqtt_publisher.h (interface d'envoi), ha_discovery (découverte Home Assistant, sans matériel), mqtt_command (ordres reçus), mqtt_reconnect_logic (reconnexion), mqtt_topic (noms des topics), syslog_client, version_info
  src/display/     oled, text_scroller, page_picker (page affichée : boucle, précédente/suivante, figer)
  src/core/        console (commandes), log_buffer, nvs, file_system, safe_file (écriture et remplacement sans perte), utils, delegate, tokens, firmware_version, battery, power_source (branchée ou sur batterie, d'après la tension), power_saver (économie sur batterie)
  include/         SEULEMENT les réglages : user_config.h, board_config.h
  data/            copié tel quel dans la mémoire LittleFS de la carte (data_dir par défaut de PlatformIO)
  test/            tests unitaires (test_native/, faux en-têtes dans stubs/)
  certs/           github-ca.pem (racines Sectigo + ISRG X1/X2, intégré au firmware Heltec seulement) + notice github-ca.md
  scripts/         firmware_version.py (numéro de version : firmware/VERSION, -dev en local, tag pour une version publiée) ; optimization_profile.py (`-O3` pour le chemin radio, `-Os` pour le reste)
web/               interface web (Preact + Tailwind 4 + Vite)
docs/              documentation Antora FR + EN
.github/workflows/ ci.yml (chaque envoi : lint web + C++, tests, web, 3 cartes, doc, SonarQube via Cloudflare Access, action .github/actions/sonarqube) ; pages.yml (doc → GitHub Pages) ; build_and_release.yml (tag v* : toute la CI d'abord, tag = `firmware/VERSION`, texte = section `## [x.y.z]` du CHANGELOG ; `-rc.N` = pre-release ; construction sans droit d'écriture, publication dans un job à part avec `SHA256SUMS` et attestation) ; actions épinglées par SHA, outils Python dans `.github/requirements-ci.txt`, tenus à jour par Dependabot (`.github/dependabot.yml`)
```
- Noms de fichiers en `snake_case`, rangés par thème ; les **classes gardent leur nom d'origine** (`iohcRadio`…).
- `#include` du projet : chemin depuis `src/`, entre guillemets : `#include "radio/iohc_radio.h"`, `#include "user_config.h"` (`-I firmware/src` et `-I firmware/include` dans `platformio.ini`).
- `firmware/include/user_config.h` : réglages par défaut et **noms du projet** (`DEVICE_HOSTNAME` (nom par défaut ; nom réel : `deviceHostname()`), `SETUP_AP_SSID`, `GATEWAY_NAME`, `MQTT_BASE_TOPIC` = `havenio`, `MQTT_ID_PREFIX` = `havenio_`) : les utiliser au lieu d'écrire les noms en dur.
- MQTT : noms des topics dans `network/mqtt_topic.h` (`MQTT_PREFIX`, `AVAILABILITY_TOPIC`…, `blindTopic()`), lus avec `parseBlindTopic()` ; identifiants HA avec `haId()` et `MQTT_ID_PREFIX` (`network/ha_discovery`, testés : un identifiant changé = une nouvelle entité) ; passerelle `havenio_gateway`. La bibliothèque MQTT ne s'utilise que dans `network/mqtt_connection` ; ailleurs : les fonctions de `network/mqtt.h` (`mqttConnected()`, `publish…()`). Un nouveau message de découverte va dans `ha_discovery` (il passe par `MqttPublisher`, donc testable), un nouvel ordre reçu dans `mqtt_command`.
- Tâches simultanées (web, MQTT, console, radio, suivi des positions) : réglages MQTT seulement via `getMqttSettings()` / `setMqttSettings()` / `mqttDiscoveryTopic()` (jamais `mqtt_*` hors de `mqtt.cpp` ; la connexion n'est réglée et ouverte que par la tâche MQTT) ; liste des volets via `getRemotes()` (copie) et les méthodes de `iohcRemote1W` (verrou `ListGuard`) ; commandes via `Cmd::execute()` ; émission radio sous `txMutex`.
- Journal : toujours `logDebug` / `logInfo` / `logWarning` / `logError` (`core/log_buffer.h`, format vérifié par le compilateur). `logDebug` = port série seulement (clés, traces). Restent sur `Serial` : les longues réponses de la console (`help`, `list1W`, `cat`, `dump`). Restent en `ets_printf` : les traces du minuteur d'émission radio (sans verrou). Radio : tout nouveau scan (beaucoup de trames) commence par `txAirtimeAllowsScan()` (`radio/tx_airtime.h`, limite `TX_AIRTIME_LIMIT_PERCENT`) ; les ordres aux volets ne sont jamais bloqués. Fichiers : `fileExists()` / `removeFile()` (`core/file_system.h`) au lieu de `LittleFS.exists/remove`, qui affichent une fausse erreur.
- Écran (`display/oled.cpp`) : pages construites à chaque affichage depuis les copies (`getRemotes()`, `getEntries()`, `getHeardDevices()`), batterie via `getBatteryStatus()` (`core/battery`, broches dans `board_config.h`), appareils entendus via `recordHeard()` (`devices/heard_devices`). Textes de l'écran en anglais, noms passés par `toScreenText()` (accents).
- Objets uniques (`getInstance()`) : variable `static` locale créée une seule fois ; leur `load()` ne doit jamais rappeler leur propre `getInstance()` (blocage).
- WiFiManager a été retiré (portail maison dans `network/wifi_connection`) : ne pas le remettre.
- `firmware/data/1W.json`, `RemoteMap.json`, `Cozy2W.json`, `sysTable.json` : livrés **vides** (`{}`). Ne mettre dans `data/` que des fichiers lus par le firmware.
- **Rien en dur, rien de mort** : aucune adresse d'appareil, clé ou nom écrit dans le code (adresse 2W de la carte : `iohcDevice::gatewayAddress()`, tirée de la MAC ; appareils visés : argument de la commande ou fichier JSON ; noms : `user_config.h`). Seules les constantes de la norme io-homecontrol (codes de commande, adresses de diffusion, clé de transfert publique) restent dans le code, nommées. Pas de code en commentaire, pas de fonction ni de variable jamais utilisée, pas de branche pour du matériel absent (ESP8266, CC1101). Vérifier avec `cppcheck --enable=unusedFunction,style`.

## Interface web (`web/`)
- Écrans dans `web/src/pages/`, état partagé `web/src/store.jsx`, traductions `web/src/i18n/*.js` : en, fr, de, nl, it, es, pt (l'anglais est la référence et la langue par défaut), portail Wi-Fi `web/src/setup.jsx`, page invité `web/src/guest.jsx` (`/guest.html`), icônes `lucide-preact`, police Plus Jakarta Sans embarquée.
- `npm run build` → écrit `firmware/data/web_interface_data/` (fichiers `.gz` seulement, dossier `/a/`). **Ne jamais modifier ce dossier à la main** : il est effacé à chaque construction.
- `npm test` : tests Vitest (`web/test/`, 67 tests, faux tableau de bord de la carte dans `test/fake_board.js`), aussi dans la CI ; `npm run coverage` pour la couverture (SonarQube). Ajouter un test quand on change un écran ou `api.js`.
- `npm run lint` : ESLint (`web/eslint.config.js`), doit finir sans erreur (la CI bloque sur les erreurs, pas sur les avertissements).
- `npm run mock` : faux serveur de la carte (`web/mock/server.mjs`, données inventées, port 8080). `npm run dev` : développement (proxy vers le mock ou `HAVEN_DEVICE=http://<ip>`).
- Tout doit marcher **hors ligne** (portail sans Internet) : pas de CDN. Seule exception : la carte *Mise à jour* demande la dernière version à `api.github.com` depuis le navigateur (`web/src/version.js`) ; sans Internet, elle affiche simplement « impossible de vérifier ».
- Promesses : toujours `await`, `.catch(...)` ou `void` (sinon SonarQube compte un bug, règle S9383, et bloque la PR).
- Tailwind ne voit que les classes écrites en entier : pas de `btn-${x}`.
- Le portail (`setupPortalGuard`) n'autorise que `/setup.html` et `/a/*` : garder les fichiers construits sous `/a/`.
- Sécurité de l'API (`securityGuard` dans `web_server.cpp`) : toute requête non GET vers `/api/` doit porter l'en-tête `X-Haven-Request` (ajouté par `web/src/api.js` : passer toujours par `api`) ; `/api/` et `/ws` ne répondent qu'à une IP ou un nom local ; mot de passe web (Digest, NVS `web_password`, commande `webPass`) choisi sur `setup.html` à la première installation, jamais remplaçable depuis le portail. Règles dans `network/web_auth_logic` (testées) ; les envois de fichiers les appliquent dès leur premier morceau (`uploadAllowed`, sinon rien n'est écrit) ; la connexion Digest est vérifiée par la carte (nonce donné, compteur `nc` une seule fois, adresse signée) ; sur le réseau de configuration, l'API Wi-Fi demande le mot de passe une fois choisi ; le changer demande l'actuel. Page invité : seules `isGuestUrl()` (`network/guest_access`) passent sans mot de passe, et seulement si elle est active et que la demande vient du réseau de la maison (`isHomeNetworkRequest`) ; toute adresse avec `..` est refusée. Ne jamais renvoyer un mot de passe ou une clé dans une réponse ou sur MQTT.
- Réponses JSON (`jsonGet` / `jsonPost` dans `web_server.cpp`) : une fonction qui répond elle-même une erreur (`request->send(403, …)`) est respectée grâce à `responded()`. `isSent()` seul ne suffit pas : il ne devient vrai qu'une fois la réponse partie sur le réseau (l'erreur était remplacée par un `200 {}`).

## Compiler le firmware
- Cartes : `HeltecLoraV2ESP32`, `LilyGoLoraESP32`, `LilyGoT3S3`. Toutes les commandes `pio` se lancent **depuis la racine** (là où est `platformio.ini`). Le certificat intégré s'appelle `_binary_firmware_certs_github_ca_pem_*` (le nom suit son chemin).
- **Compiler dans WSL (Ubuntu)**, comme la CI : PlatformIO dans `~/.pio-venv`, dans une copie sous `~` (bien plus rapide que `/mnt/d`) :
  ```
  wsl -d Ubuntu -- bash -lc 'rm -rf ~/haven-build && mkdir ~/haven-build && cd /mnt/d/code_src/perso/HomeAssistant && cp -r platformio.ini firmware ~/haven-build/ && cd ~/haven-build && ~/.pio-venv/bin/pio run'
  ```
- Les 3 cartes doivent compiler **sans aucun avertissement** (vérifier avec `grep -ic warning` sur le journal complet, pas seulement les lignes `error`).
- Sous Windows directement, la **T3S3 échoue** (commande du compilateur > 32 767 caractères). Ce n'est pas un bug du code.
- Système de fichiers : `pio run -e <carte> -t buildfs` (après `npm run build` dans `web/` si l'interface a changé).
- clang-tidy : `pio check -e HeltecLoraV2ESP32 --skip-packages` (règles dans `.clang-tidy`, seulement bugs, sécurité, performance). Rapports pour Sonar (plugin sonar-cxx) : `.github/scripts/`.
- Lint C++ (comme la CI, dans `firmware/`) : `cppcheck --quiet --inline-suppr --std=c++17 --language=c++ -I src -I include -D ARDUINO -D ESP32 --suppress=missingIncludeSystem --error-exitcode=1 src` ; un faux positif se masque avec `// cppcheck-suppress <id>` juste au-dessus de la ligne, avec un commentaire qui explique.
- Tests unitaires : `pio test -e native` (sans carte, aussi dans la CI) (il faut `g++`). 87 tests : `test_main.cpp` (AES, hexadécimal, découpage des commandes, signature 1W, position des volets, sujets MQTT, version, batterie et alimentation, page invité, économie de batterie, scan Wi-Fi, envoi de sauvegarde, branchée ou sur batterie, page de l'écran) et `test_devices.cpp` (trames en texte, objets découverts, appareils entendus, fichiers des télécommandes et de la table système, défilement du texte de l'écran, temps d'émission radio, règles des volets 1W, fenêtre de découverte, fichiers sans perte) et `test_security.cpp` (règles des requêtes web, connexion Digest, bornes du réseau de secours) et `test_mqtt.cpp` (noms des topics, ordres reçus, reconnexion, découverte Home Assistant avec un faux `MqttPublisher`). Faux en-têtes dans `test/stubs/` : horloge (`esp_timer.h`), système de fichiers en mémoire (`FS.h`, `LittleFS.h`, avec renommage et suppression). Ajouter un test quand on touche à ces calculs. Les décisions se mettent dans un petit fichier sans matériel (ex. `core/power_save_logic`, `network/wifi_scan_logic`, `network/backup_upload_guard`, `network/web_auth_logic`, `devices/remote_1w_logic`, `network/mqtt_command`, `network/mqtt_reconnect_logic`), testé sur PC ; le fichier qui pilote le matériel ne fait qu'appliquer. Couverture : `pio test -e native_coverage` + gcovr (CI, SonarQube ; fichiers matériel exclus dans `sonar-project.properties`, avec la raison ; un fichier qui ne fait que calculer n'est jamais exclu, même dans `radio/` ou `display/`).
- **Versions figées** : `espressif32@8.0.0` (PlatformIO officiel : Arduino 3.3.12, ESP-IDF 5.5), bibliothèques avec `@ ~x.y.z`. Ne pas monter à 9.x (Arduino 4.0, ESP-IDF 6) sans porter le chiffrement AES (`mbedtls/aes.h` n'y est plus accessible : passer par PSA Crypto ou `esp_aes`). La plateforme impose `CORE_DEBUG_LEVEL=0` : retiré par `build_unflags` (sinon nos `-D` sont redéfinis en silence).
- Place utilisée : Heltec ~52 %, LilyGo T3 ~76 %, T3S3 ~75 % (Arduino 3, vérifié le 2026-12-31). Les deux LilyGo n'ont pas d'OTA (`no_ota.csv`) et ne contactent pas GitHub (`-DUPDATE_CHECK_IN_BROWSER`, sans certificat) : une requête HTTPS prend jusqu'à 100 Ko de mémoire et les faisait redémarrer ; c'est la page web qui vérifie (`web/src/version.js`, `versionCheckBy` et `releaseRepo` dans `/api/info`). La Heltec fait les deux : la carte vérifie elle-même (une fois l'heure réglée, pour Home Assistant) et la page aussi.
- Compilateur : GCC 14.2 d'Espressif (`toolchain-xtensa-esp-elf`), imposé par Arduino 3.3.12. Les faux avertissements `maybe-uninitialized` du code d'Arduino (en `-O3`) sont coupés pour les autres (`-Wno-maybe-uninitialized`) et gardés pour le nôtre (`build_src_flags`). Les tests sur PC utilisent le `g++` du système.
- **Mémoire** : il reste ~100 Ko libres (plus grand bloc 40–60 Ko) sur une carte sans PSRAM. Une requête HTTPS en prend 60 à 100 Ko : n'en ajouter aucune sur la carte. Un manque de mémoire arrête la carte même avec un `try/catch` (`std::bad_alloc` ne peut pas être créé) : ne pas compter dessus. Suivre la mémoire dans *Réglages → Système* ou `/api/info` (`heapFree`, `heapMinFree`, `heapLargestBlock`).
- Optimisation par fichier (`firmware/scripts/optimization_profile.py`) : `-O3` (vitesse) pour le chemin radio (`RADIO_PATH` : `radio/iohc_radio`, `sx1276`, `ticker_us`, `protocol/`, `devices/remote_1w`, `main.cpp`), `-Os` (taille) pour tout le reste (web, MQTT, écran, console…), ~210 Ko gagnés. Un nouveau fichier est en `-Os` sauf s'il est ajouté à `RADIO_PATH`. Ne pas mettre `-Os` dans `build_flags` : il est retiré par `build_unflags` (le code se retrouvait sans aucune optimisation, 124 %).
- **Pas de flux C++** (`<sstream>`, `<iostream>`, `<iomanip>`, `std::stringstream`) : ils ajoutent ~170 Ko (`std::locale`). Utiliser `snprintf`, `appendf`, `bytesToHexString()`, `tokenize()` (`core/tokens`).

## Documentation (Antora)
- `docs/antora-playbook.yml`, composant `haven-io`, versions `fr` et `en` : **mêmes noms de fichiers** dans `docs/fr/...` et `docs/en/...`.
- Attributs communs (`{project-name}`, `{mdns-host}`, `{repo-url}`…) : les utiliser au lieu d'écrire les valeurs en dur.
- Thème dans `docs/supplemental-ui/` (`partials/*.hbs`, `css/sqidram.css`). Dans les partials, `site.keys` en camelCase.
- Diagrammes : blocs `[source,mermaid]`.
- Antora exige un **dépôt Git** comme source : tant que le dossier n'en est pas un, copier `docs/fr` et `docs/en` dans un dépôt Git temporaire pour tester.
- Toujours vérifier : `npx antora <playbook> --log-failure-level=warn` sans avertissement.
- Adresses en ligne : `https://sisram-fr.github.io/haven-io/` (ouvre l'anglais) ; pages sous `https://sisram-fr.github.io/haven-io/haven-io/<en|fr>/<page>.html` (le composant `haven-io` s'ajoute au chemin). Vérifier un lien avant de le donner.
- API HTTP : décrite dans `docs/openapi.yaml` (OpenAPI 3.1, anglais) ; la page `api-reference.adoc` est générée par `docs/extensions/openapi-pages.js` (ne pas l'écrire à la main). Toute route ajoutée, retirée ou changée dans `web_server.cpp` se reporte dans ce fichier ; `info.version` suit `firmware/VERSION`. Vérifier avec `node .github/scripts/check_openapi.mjs` (aussi dans la CI). `npm run build` (web) le copie en `/openapi.json` sur la carte (lien *Réglages → Système*).

## Règles de travail
- Skills du projet (`.claude/skills/`, publics : rien de personnel dedans) : `/check` (toutes les vérifications de la CI en local, avant une PR ou une version), `/flash` (installer une version sur une carte sans perdre ses volets) et `/release` (rc ou version finale, jusqu'à la vérification des fichiers publiés). Les suivre plutôt que refaire les étapes à la main.
- Ne jamais mettre de mot de passe, clé ou jeton dans le code, `firmware/data/` ou `web/` (tout est public, y compris dans les `.bin`).
- Identifiants techniques fixés **avant la première installation** : topics `havenio/…`, identifiants `havenio_…`, format de `1W.json`. Ne plus les changer une fois des cartes installées (Home Assistant créerait de nouvelles entités).
- README court en 7 langues (`README.md` en anglais + `README.fr/de/nl/it/es/pt.md`) : description, prérequis, contribuer ; le détail est dans la doc (https://sisram-fr.github.io/haven-io/, publiée par `pages.yml`). Toute modification se fait dans les 7.
- Crédits des auteurs d'origine : README, `NOTICE.md`, page `fork.adoc` de la doc (pas dans l'interface web).
- Ajout, retrait ou mise à jour d'une bibliothèque (`firmware/platformio.ini`, `web/package.json`, `docs/`) : mettre à jour `THIRD-PARTY-LICENSES.md` (version, licence).
- Après une modification visible : mettre à jour la doc (FR + EN), `fork.adoc` (tableau des différences) et `CHANGELOG.md`.
- Règles GitHub (rulesets) : `develop` = pull request + CI (4 étapes : web, lint C++, tests + 3 cartes, doc), pas de force push ni de suppression ; `main` = branche stable (pull request depuis `develop` + mêmes 4 étapes, fusion *merge* seulement), pas de force push ni de suppression ; tags `v*` créés par les mainteneurs seulement, jamais déplacés ni supprimés ; l'administrateur contourne (push direct possible). Branches fusionnées supprimées automatiquement. Renommer une étape de `ci.yml` = mettre à jour les rulesets de `develop` et `main`. Règles de contribution : `CONTRIBUTING.md` (anglais).
## Essais sur une carte
- Carte de test : LilyGo T3 V1.6.1 (`LilyGoLoraESP32`) en USB. Partitions (`no_ota.csv`) : NVS `0x9000` (`0x5000`), firmware `0x10000`, système de fichiers `0x210000` (`0x1E0000`). esptool à 460800 bauds (921600 échoue).
- **Avant tout flash** : lire le système de fichiers de la carte (`read_flash 0x210000 0x1E0000`), le garder, et reconstruire l'image en y remettant ses `1W.json`, `RemoteMap.json`, `Cozy2W.json`, `sysTable.json`. Ne jamais remettre des compteurs (`sequence`) plus anciens que ceux de la carte. mklittlefs ne relit pas un système de fichiers réécrit par la carte : passer par la bibliothèque Python `littlefs`.
- Lire ou écrire la mémoire redémarre la carte (volets « indisponibles » ~30 s dans Home Assistant) : vérifier d'abord qu'aucun volet ne bouge. Ne commander un volet que si l'utilisateur le demande.
- Journal série sans redémarrer la carte : ouvrir le port avec DTR et RTS à faux. Plantage : décoder la trace avec `xtensa-esp32-elf-addr2line -pfiC -e firmware.elf <adresses>`.
- Après un nouveau système de fichiers, le navigateur peut garder l'ancienne interface : *Réglages → Système → Vider le cache de l'interface*.
- Le mot de passe web est tapé par l'utilisateur, jamais par l'assistant.

## Publier une version
- Les changements s'accumulent sous `## [Unreleased]` du CHANGELOG. Pour une release candidate : les déplacer dans `## [x.y.z]` sous `### New in x.y.z-rc.N` (commit « Changelog: pending changes become part of x.y.z (rc.N) »), PR `develop` → `main` (« Release x.y.z-rc.N », fusion *merge*), puis tag annoté `vx.y.z-rc.N` (message « Haven-io x.y.z-rc.N ») sur le commit de fusion de `main`. Version finale : même chemin, tag `vx.y.z`. Un défaut trouvé pendant les essais d'une rc va sous `### Fixed (found while testing x.y.z-rc.N)`.
- Le workflow donne au firmware le numéro du tag (`RELEASE_VERSION`) et échoue si un `firmware.bin` ne le porte pas (ou porte `-dev`). Après la publication : `sha256sum -c SHA256SUMS --ignore-missing` et `gh attestation verify <fichier> --repo sisram-fr/haven-io`, puis vérifier le numéro au démarrage de la carte (« Firmware version: … »).
- Monter `firmware/VERSION` (et `info.version` de `docs/openapi.yaml`) avant de commencer la version suivante.

## Dépôt GitHub
- Dépôt GitHub `sisram-fr/haven-io` : branche par défaut **`develop`** (la doc est publiée depuis `develop`) ; `main` = dernière version publiée (version : pull request `develop` → `main`, puis tag `v*` sur `main`) ; l'ancien code de rspaargaren est repéré par le tag `upstream-rspaargaren`. Ne pas utiliser le mot « master ». Le dossier local n'est pas encore un clone Git : faire une sauvegarde avant les modifications importantes.
