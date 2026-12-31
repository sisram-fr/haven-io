# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

[English](README.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Nederlands](README.nl.md) · **Italiano** · [Español](README.es.md) · [Português](README.pt.md)

Haven-io è un gateway per la casa, su una scheda ESP32 con radio SX1276. Comanda i tuoi dispositivi **io-homecontrol**
(tapparelle e finestre da tetto Somfy, Velux…) da un'interfaccia web e da **Home Assistant**, dove compaiono da soli (rilevamento MQTT).
Tutto resta a casa tua: niente cloud, niente account, l'interfaccia funziona senza Internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io su una scheda LilyGo T3 V1.6.1 con antenna a 868 MHz, in una piccola scatola con la batteria" width="420"></p>

📖 **Documentazione:** https://sisram-fr.github.io/haven-io/

## Requisiti

**Per usarlo**
- Una scheda ESP32 con radio SX1276 a **868 MHz**: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 o LilyGo T3-S3.
- Dispositivi io-homecontrol (tapparelle e finestre 1W) e il loro telecomando originale, per l'associazione.
- Home Assistant con un broker MQTT (per esempio il componente aggiuntivo Mosquitto). Facoltativo: l'interfaccia web funziona anche da sola.
- Un cavo USB e un computer per la prima installazione.

**Per compilarlo**
- [PlatformIO](https://platformio.org/) (firmware), Node.js 20.19 o più recente (interfaccia web e documentazione).

## Contribuire

Ogni aiuto è benvenuto: segnalazioni di bug, idee, codice, traduzioni.
Le regole e i controlli da eseguire sono in [CONTRIBUTING.md](CONTRIBUTING.md) (in inglese). Il branch `develop` accetta modifiche solo tramite una pull request, una volta superata la CI.

1. Segnala un bug o proponi un'idea nelle [issue](https://github.com/sisram-fr/haven-io/issues).
2. Per una modifica: fai un fork del repository, crea un branch, poi apri una pull request.
3. Prima di inviarla, verifica che tutto si compili: `pio test -e native && pio run` (dalla cartella principale), e `cd web && npm run lint && npm test && npm run build`. Gli stessi controlli vengono eseguiti automaticamente a ogni pull request.
4. Una modifica visibile? Aggiorna la documentazione (francese **e** inglese) e aggiungi una riga in [`CHANGELOG.md`](CHANGELOG.md).
5. Non mettere mai una password, una chiave o un token nel codice: tutto è pubblico.

Le traduzioni dell'interfaccia sono in [`web/src/i18n/`](web/src/i18n/) (l'inglese è il riferimento).

## Sostenere il progetto

Haven-io è gratuito. Se ti è utile, puoi sostenerne lo sviluppo su [Ko-fi](https://ko-fi.com/saidlasram) ☕

## Crediti e licenza

Haven-io è un prodotto [sqidram](https://github.com/sisram-fr). Si basa sul lavoro di
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) e [Velocet](https://github.com/Velocet/iown-homecontrol). Grazie a loro.

Licenza [Apache 2.0](LICENSE) — vedi anche [NOTICE](NOTICE.md) e le [licenze dei componenti di terze parti](THIRD-PARTY-LICENSES.md). Nessun legame con Somfy o Velux.
