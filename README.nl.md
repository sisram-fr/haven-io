# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

[English](README.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · **Nederlands** · [Italiano](README.it.md) · [Español](README.es.md) · [Português](README.pt.md)

Haven-io is een gateway voor thuis, op een ESP32-bord met een SX1276-radio. Het bedient uw **io-homecontrol**-apparaten
(rolluiken en dakramen van Somfy, Velux…) via een webinterface en via **Home Assistant**, waar ze vanzelf verschijnen (MQTT-discovery).
Alles blijft thuis: geen cloud, geen account, de interface werkt zonder internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io op een LilyGo T3 V1.6.1-bord met 868 MHz-antenne, in een klein doosje met batterij" width="420"></p>

📖 **Documentatie:** https://sisram-fr.github.io/haven-io/

## Vereisten

**Om het te gebruiken**
- Een ESP32-bord met een SX1276-radio op **868 MHz**: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 of LilyGo T3-S3.
- io-homecontrol-apparaten (1W-rolluiken en -ramen) en hun originele afstandsbediening, om te koppelen.
- Home Assistant met een MQTT-broker (bijvoorbeeld de Mosquitto-add-on). Optioneel: de webinterface werkt ook zelfstandig.
- Een USB-kabel en een computer voor de eerste installatie.

**Om het te compileren**
- [PlatformIO](https://platformio.org/) (firmware), Node.js 20.19 of nieuwer (webinterface en documentatie).

## Bijdragen

Bijdragen zijn welkom: foutmeldingen, ideeën, code, vertalingen.
De regels en de uit te voeren controles staan in [CONTRIBUTING.md](CONTRIBUTING.md) (in het Engels). De branch `develop` aanvaardt wijzigingen alleen via een pull request, zodra de CI geslaagd is.

1. Meld een fout of stel een idee voor in de [issues](https://github.com/sisram-fr/haven-io/issues).
2. Voor een wijziging: fork de repository, maak een branch en open daarna een pull request.
3. Controleer voor het insturen of alles bouwt: `pio test -e native && pio run` (vanuit de hoofdmap), en `cd web && npm run lint && npm test && npm run build`. Dezelfde controles draaien automatisch bij elke pull request.
4. Een zichtbare wijziging? Werk de documentatie bij (Frans **en** Engels) en voeg een regel toe aan [`CHANGELOG.md`](CHANGELOG.md).
5. Zet nooit een wachtwoord, sleutel of token in de code: alles is openbaar.

De vertalingen van de interface staan in [`web/src/i18n/`](web/src/i18n/) (Engels is de referentie).

## Het project steunen

Haven-io is gratis. Als u er iets aan hebt, kunt u de ontwikkeling steunen op [Ko-fi](https://ko-fi.com/saidlasram) ☕

## Dankwoord en licentie

Haven-io is een product van [sqidram](https://github.com/sisram-fr). Het is gebaseerd op het werk van
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) en [Velocet](https://github.com/Velocet/iown-homecontrol). Dank aan hen.

Licentie [Apache 2.0](LICENSE) — zie ook [NOTICE](NOTICE.md) en de [licenties van externe componenten](THIRD-PARTY-LICENSES.md). Niet verbonden aan Somfy of Velux.
