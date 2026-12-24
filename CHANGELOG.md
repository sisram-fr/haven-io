# Journal des versions

Toutes les évolutions notables de Haven-io sont listées ici.
Format : [Keep a Changelog](https://keepachangelog.com/fr/1.1.0/), versions : [SemVer](https://semver.org/lang/fr/).

## [Non publié]

Première version de **Haven-io** (produit de la marque sqidram), reprise de [rspaargaren/iohomecontrol](https://github.com/rspaargaren/iohomecontrol)
(MiOpen.IO), lui-même basé sur les travaux de cridp et Velocet.

### Ajouté
- Interface web réécrite (Preact + Tailwind) au style sqidram : thème sombre, 5 langues complètes (français, anglais, allemand, néerlandais, italien), menu adapté au téléphone, fonctionne sans Internet.
- Portail de configuration Wi-Fi maison (réseau `haven-io-setup`), à la place de WiFiManager.
- Tests automatiques sur PC (chiffrement, signature 1W, position des volets).
- Documentation complète en français et en anglais (Antora).
- README court en 5 langues (anglais, français, allemand, néerlandais, italien) : description, prérequis, comment contribuer ; il renverra vers la documentation sur GitHub Pages.
- Faux serveur de la carte pour tester l'interface sans matériel (`npm run mock` dans `web/`).
- Vérification automatique (GitHub Actions) à chaque envoi : lint (ESLint pour le web, cppcheck pour le C++), tests, interface web, 3 cartes et documentation.
- Fichiers `NOTICE.md` (crédits et modifications) et `THIRD-PARTY-LICENSES.md` (licences des bibliothèques utilisées), joints aussi à chaque version publiée.
- Publication automatique de la documentation sur GitHub Pages (https://sisram-fr.github.io/haven-io/).

### Modifié
- Projet réorganisé : `firmware/` (code rangé par thème), `web/`, `docs/` ; `platformio.ini` à la racine, pour ouvrir le projet directement dans VS Code ou CLion.
- Topics MQTT `havenio/…` et identifiants Home Assistant `havenio_…` (réglables dans `firmware/include/user_config.h`).
- Nom du produit **Haven-io** et son logo (le symbole sqidram devenu maison), dans l'interface, la doc et sur l'écran de la carte ; la marque sqidram reste en pied de page.
- Crédits des auteurs d'origine : dans le README, la documentation et *Réglages → Système* (plus dans le pied de page).
- LilyGo T3 et T3S3 : vérification des mises à jour retirée (pas d'OTA), environ 170 Ko gagnés.

### Retiré
- Code jamais utilisé (environ 22 Ko de firmware en moins) : rejeu `discover2A` d'une trame enregistrée chez l'auteur d'origine, commandes `fake0` et `ack`, fichier `Other2W.json`, code pour la radio CC1101 et l'ESP8266, calcul du CRC (fait par la puce radio), clés d'essai, champs de trame jamais lus (`delayed` : le délai « pour laisser le temps de répondre » n'a jamais existé), fonctions de minuterie, de radio et de syslog jamais appelées, réglages en commentaire dans `platformio.ini`.

### Corrigé
- Appareils 2W : plus aucune adresse en dur. Chaque carte a sa propre adresse 2W, tirée de son adresse MAC (avant : `BA11AD`, la même pour toutes) ; le nom envoyé est `GATEWAY_NAME` (avant : « MY_GATEWAY »). Les radiateurs sont gardés dans `Cozy2W.json` (livré vide) et gérés par `new2W`, `del2W`, `list2W` ; leurs commandes prennent une adresse facultative. `getName`, `custom` et `custom60` prennent l'adresse de l'appareil visé.
- Appareils découverts : commande `discovered` (dans le *Journal*). Le fichier `sysTable.json` s'abîmait à la 2e découverte (écrit à la suite au lieu d'être remplacé).
- La boucle principale occupait un cœur du processeur à 100 % : elle fait maintenant une pause de 10 ms.
- Radio : plus de message sur le port série à chaque changement d'état (il ralentissait la réception).
- Bibliothèque MQTT (fork HeMan) figée sur un commit précis : la compilation ne change plus quand ce dépôt bouge.
- Volet inconnu dans une commande : signalé dans le *Journal* (avant : port série seulement).
- Commande `scanMode` : elle visait l'adresse d'un appareil de l'auteur d'origine écrite dans le code ; elle prend maintenant l'adresse à tester (`scanMode 1a2b3c`). Le résultat de `scanDump` s'affiche aussi dans le *Journal* de l'interface web (avant : câble USB seulement).
- Durée de fonctionnement : l'abréviation du jour suit maintenant la langue de l'interface (elle restait « j » partout).
- Lecture des objets enregistrés : un texte trop long dans le fichier ne peut plus écrire hors de la mémoire prévue.
- Écran OLED : le nom d'une télécommande inconnue pouvait s'afficher abîmé (texte lu après sa destruction).
- Fuite de mémoire à l'envoi radio, stabilité de la connexion temps réel, de MQTT et du journal (corrections reprises de djbenbe).
