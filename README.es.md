# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

[English](README.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Nederlands](README.nl.md) · [Italiano](README.it.md) · **Español** · [Português](README.pt.md)

Haven-io es una pasarela doméstica basada en una placa ESP32 con una radio SX1276. Controla tus dispositivos **io-homecontrol**
(persianas y ventanas de tejado Somfy, Velux…) desde una interfaz web y desde **Home Assistant**, donde aparecen solos (descubrimiento MQTT).
Todo se queda en casa: sin nube, sin cuenta, la interfaz funciona sin Internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io en una placa LilyGo T3 V1.6.1 con su antena de 868 MHz, en una cajita con su batería" width="420"></p>

📖 **Documentación:** https://sisram-fr.github.io/haven-io/ (en inglés y francés)

## Requisitos

**Para usarlo**
- Una placa ESP32 con una radio SX1276 de **868 MHz**: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 o LilyGo T3-S3.
- Dispositivos io-homecontrol (persianas y ventanas 1W) y su mando original, para el emparejamiento.
- Home Assistant con un broker MQTT (por ejemplo el complemento Mosquitto). Opcional: la interfaz web funciona sola.
- Un cable USB y un ordenador para la primera instalación.

**Para compilarlo**
- [PlatformIO](https://platformio.org/) (firmware), Node.js 20.19 o posterior (interfaz web y documentación).

## Contribuir

Las contribuciones son bienvenidas: informes de errores, ideas, código, traducciones.
Las reglas y las comprobaciones que hay que ejecutar están en [CONTRIBUTING.md](CONTRIBUTING.md) (en inglés). La rama `develop` solo acepta cambios mediante una pull request, una vez que pasa la CI.

1. Informa de un error o propón una idea en las [issues](https://github.com/sisram-fr/haven-io/issues).
2. Para un cambio: haz un fork del repositorio, crea una rama y abre una pull request.
3. Antes de enviarla, comprueba que todo compila: `pio test -e native && pio run` (desde la raíz), y `cd web && npm run lint && npm test && npm run build`. Las mismas comprobaciones se ejecutan automáticamente en cada pull request.
4. ¿Un cambio visible? Actualiza la documentación (en francés **y** en inglés) y añade una línea a [`CHANGELOG.md`](CHANGELOG.md).
5. No pongas nunca una contraseña, clave o token en el código: todo es público.

Las traducciones de la interfaz están en [`web/src/i18n/`](web/src/i18n/) (el inglés es la referencia).

## Apoyar el proyecto

Haven-io es gratuito. Si te resulta útil, puedes apoyar su desarrollo en [Ko-fi](https://ko-fi.com/saidlasram) ☕

## Créditos y licencia

Haven-io es un producto de [sqidram](https://github.com/sisram-fr). Se basa en el trabajo de
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) y [Velocet](https://github.com/Velocet/iown-homecontrol). Gracias a ellos.

Licencia [Apache 2.0](LICENSE) — consulta también el [NOTICE](NOTICE.md) y las [licencias de terceros](THIRD-PARTY-LICENSES.md). Sin relación con Somfy ni Velux.
