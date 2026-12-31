# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

[English](README.md) · **Français** · [Deutsch](README.de.md) · [Nederlands](README.nl.md) · [Italiano](README.it.md) · [Español](README.es.md) · [Português](README.pt.md)

Haven-io est une passerelle pour la maison, sur une carte ESP32 avec une radio SX1276. Elle pilote vos appareils **io-homecontrol**
(volets et fenêtres de toit Somfy, Velux…) depuis une interface web et depuis **Home Assistant**, où ils apparaissent tout seuls (découverte MQTT).
Tout reste chez vous : pas de cloud, pas de compte, l'interface marche sans Internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io sur une carte LilyGo T3 V1.6.1 avec son antenne 868 MHz, dans une petite boîte avec sa batterie" width="420"></p>

📖 **Documentation :** https://sisram-fr.github.io/haven-io/

## Prérequis

**Pour l'utiliser**
- Une carte ESP32 avec une radio SX1276 **868 MHz** : Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 ou LilyGo T3-S3.
- Des appareils io-homecontrol (volets et fenêtres 1W) et leur télécommande d'origine, pour l'appairage.
- Home Assistant avec un serveur MQTT (par exemple le module Mosquitto). Facultatif : l'interface web marche seule.
- Un câble USB et un ordinateur pour la première installation.

**Pour le compiler**
- [PlatformIO](https://platformio.org/) (firmware), Node.js 20.19 ou plus récent (interface web et documentation).

## Contribuer

Toute aide est la bienvenue : signaler un bug, proposer une idée, du code, des traductions.
Les règles et les vérifications à lancer sont dans [CONTRIBUTING.md](CONTRIBUTING.md) (en anglais). La branche `develop` n'accepte les changements que par une pull request, une fois la CI passée.

1. Signalez un bug ou proposez une idée dans les [issues](https://github.com/sisram-fr/haven-io/issues).
2. Pour une modification : faites un fork du dépôt, créez une branche, puis ouvrez une *pull request*.
3. Avant de l'envoyer, vérifiez que tout se construit : `pio test -e native && pio run` (depuis la racine), et `cd web && npm run lint && npm test && npm run build`. Les mêmes vérifications tournent automatiquement sur chaque pull request.
4. Un changement visible ? Mettez à jour la documentation (français **et** anglais) et ajoutez une ligne dans [`CHANGELOG.md`](CHANGELOG.md).
5. Ne mettez jamais de mot de passe, de clé ou de jeton dans le code : tout est public.

Les traductions de l'interface sont dans [`web/src/i18n/`](web/src/i18n/) (l'anglais sert de référence).

## Soutenir le projet

Haven-io est gratuit. S'il vous est utile, vous pouvez soutenir son développement sur [Ko-fi](https://ko-fi.com/saidlasram) ☕

## Crédits et licence

Haven-io est un produit [sqidram](https://github.com/sisram-fr). Il est basé sur le travail de
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) et [Velocet](https://github.com/Velocet/iown-homecontrol). Merci à eux.

Licence [Apache 2.0](LICENSE) — voir aussi [NOTICE](NOTICE.md) et les [licences des composants tiers](THIRD-PARTY-LICENSES.md). Sans lien avec Somfy ni Velux.
