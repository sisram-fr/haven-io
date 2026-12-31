# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

[English](README.md) · [Français](README.fr.md) · **Deutsch** · [Nederlands](README.nl.md) · [Italiano](README.it.md) · [Español](README.es.md) · [Português](README.pt.md)

Haven-io ist ein Gateway für das Zuhause, auf einem ESP32-Board mit SX1276-Funkmodul. Es steuert Ihre **io-homecontrol**-Geräte
(Rollläden und Dachfenster von Somfy, Velux…) über eine Weboberfläche und über **Home Assistant**, wo sie von selbst erscheinen (MQTT-Discovery).
Alles bleibt bei Ihnen zu Hause: keine Cloud, kein Konto, die Oberfläche funktioniert ohne Internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io auf einem LilyGo-T3-V1.6.1-Board mit 868-MHz-Antenne, in einer kleinen Box mit Akku" width="420"></p>

📖 **Dokumentation:** https://sisram-fr.github.io/haven-io/

## Voraussetzungen

**Zur Nutzung**
- Ein ESP32-Board mit SX1276-Funkmodul **868 MHz**: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 oder LilyGo T3-S3.
- io-homecontrol-Geräte (1W-Rollläden und -Fenster) und ihre Original-Fernbedienung zum Anlernen.
- Home Assistant mit einem MQTT-Broker (zum Beispiel das Mosquitto-Add-on). Optional: Die Weboberfläche funktioniert auch allein.
- Ein USB-Kabel und ein Computer für die erste Installation.

**Zum Kompilieren**
- [PlatformIO](https://platformio.org/) (Firmware), Node.js 20.19 oder neuer (Weboberfläche und Dokumentation).

## Mitwirken

Beiträge sind willkommen: Fehlermeldungen, Ideen, Code, Übersetzungen.
Die Regeln und die auszuführenden Prüfungen stehen in [CONTRIBUTING.md](CONTRIBUTING.md) (auf Englisch). Der Branch `develop` nimmt Änderungen nur über einen Pull Request an, sobald die CI erfolgreich ist.

1. Melden Sie einen Fehler oder schlagen Sie eine Idee in den [Issues](https://github.com/sisram-fr/haven-io/issues) vor.
2. Für eine Änderung: Forken Sie das Repository, erstellen Sie einen Branch und öffnen Sie dann einen Pull Request.
3. Prüfen Sie vor dem Senden, dass alles baut: `pio test -e native && pio run` (im Hauptordner) und `cd web && npm run lint && npm test && npm run build`. Dieselben Prüfungen laufen automatisch bei jedem Pull Request.
4. Eine sichtbare Änderung? Aktualisieren Sie die Dokumentation (Französisch **und** Englisch) und ergänzen Sie eine Zeile in [`CHANGELOG.md`](CHANGELOG.md).
5. Niemals ein Passwort, einen Schlüssel oder ein Token in den Code schreiben: Alles ist öffentlich.

Die Übersetzungen der Oberfläche liegen in [`web/src/i18n/`](web/src/i18n/) (Englisch ist die Referenz).

## Das Projekt unterstützen

Haven-io ist kostenlos. Wenn es Ihnen nützt, können Sie seine Entwicklung auf [Ko-fi](https://ko-fi.com/saidlasram) unterstützen ☕

## Danksagung und Lizenz

Haven-io ist ein Produkt von [sqidram](https://github.com/sisram-fr). Es basiert auf der Arbeit von
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) und [Velocet](https://github.com/Velocet/iown-homecontrol). Vielen Dank an sie.

Lizenz [Apache 2.0](LICENSE) — siehe auch [NOTICE](NOTICE.md) und die [Lizenzen der Drittkomponenten](THIRD-PARTY-LICENSES.md). Keine Verbindung zu Somfy oder Velux.
