# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

**English** · [Français](README.fr.md) · [Deutsch](README.de.md) · [Nederlands](README.nl.md) · [Italiano](README.it.md) · [Español](README.es.md) · [Português](README.pt.md)

Haven-io is a home gateway built on an ESP32 board with an SX1276 radio. It controls your **io-homecontrol** devices
(Somfy, Velux… blinds and roof windows) from a web interface and from **Home Assistant**, where they appear on their own (MQTT discovery).
Everything stays at home: no cloud, no account, the interface works without Internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io on a LilyGo T3 V1.6.1 board with its 868 MHz antenna, in a small box with its battery" width="420"></p>

📖 **Documentation:** https://sisram-fr.github.io/haven-io/

## Requirements

**To use it**
- An ESP32 board with an SX1276 **868 MHz** radio: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 or LilyGo T3-S3.
- io-homecontrol devices (1W blinds and windows) and their original remote, for pairing.
- Home Assistant with an MQTT broker (for example the Mosquitto add-on). Optional: the web interface works on its own.
- A USB cable and a computer for the first install.

**To build it**
- [PlatformIO](https://platformio.org/) (firmware), Node.js 20.19 or later (web interface and documentation).

## Contributing

Contributions are welcome: bug reports, ideas, code, translations.
The rules and the checks to run are in [CONTRIBUTING.md](CONTRIBUTING.md) (in English). The `develop` branch only accepts changes through a pull request, once the CI passes.

1. Report a bug or suggest an idea in the [issues](https://github.com/sisram-fr/haven-io/issues).
2. For a change: fork the repository, create a branch, then open a pull request.
3. Before sending it, check that everything builds: `pio test -e native && pio run` (from the root), and `cd web && npm run lint && npm test && npm run build`. The same checks run automatically on every pull request.
4. A visible change? Update the documentation (French **and** English) and add a line to [`CHANGELOG.md`](CHANGELOG.md).
5. Never put a password, key or token in the code: everything is public.

Interface translations are in [`web/src/i18n/`](web/src/i18n/) (English is the reference).

## Support the project

Haven-io is free. If it is useful to you, you can support its development on [Ko-fi](https://ko-fi.com/saidlasram) ☕

## Credits and licence

Haven-io is a [sqidram](https://github.com/sisram-fr) product. It is based on the work of
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) and [Velocet](https://github.com/Velocet/iown-homecontrol). Thanks to them.

Licence [Apache 2.0](LICENSE) — see also [NOTICE](NOTICE.md) and the [third-party licenses](THIRD-PARTY-LICENSES.md). Not affiliated with Somfy or Velux.
