# Third-party licenses

Haven-io itself is licensed under the [Apache License 2.0](LICENSE).
It uses the third-party components below, each under its own license.
The full license texts are shipped with each component (PlatformIO and npm download them
with the source code); links are given for reference.

> Keep this list up to date when a library is added, removed or upgraded
> (`firmware/platformio.ini`, `web/package.json`, `docs/`).

## Firmware (compiled into the `.bin` files)

| Component | Version | License | Copyright / source |
|---|---|---|---|
| Arduino core for ESP32 | 2.0.17 | LGPL-2.1-or-later | Espressif Systems and contributors — https://github.com/espressif/arduino-esp32 |
| ESP-IDF (inside the Arduino core) | 4.4 | Apache-2.0 (components under their own licenses: FreeRTOS MIT, lwIP BSD-3-Clause, Mbed TLS Apache-2.0…) | Espressif Systems — https://github.com/espressif/esp-idf |
| ArduinoJson | 7.4.3 | MIT | © 2014-2026 Benoit Blanchon — https://github.com/bblanchon/ArduinoJson |
| AsyncTCP | 3.6.1 | LGPL-3.0 | Hristo Gochkov, ESP32Async — https://github.com/ESP32Async/AsyncTCP |
| ESPAsyncWebServer | 3.12.1 | LGPL-3.0 | Hristo Gochkov, ESP32Async — https://github.com/ESP32Async/ESPAsyncWebServer |
| AsyncMqttClient (fork HeMan) | 2.1.0 (commit d7c5f97) | MIT | © 2015 Marvin Roger — https://github.com/HeMan/async-mqtt-client |
| AsyncTCP (esphome, needed by AsyncMqttClient) | 2.1.4 | LGPL-3.0 | Hristo Gochkov, esphome — https://github.com/esphome/AsyncTCP |
| Adafruit SSD1306 | 2.5.18 | BSD-3-Clause | © 2012 Adafruit Industries — https://github.com/adafruit/Adafruit_SSD1306 |
| Adafruit GFX Library | 2.0.1 | BSD-2-Clause | © 2012 Adafruit Industries — https://github.com/adafruit/Adafruit-GFX-Library |
| Adafruit BusIO | 1.17.4 | MIT | © 2017 Adafruit Industries — https://github.com/adafruit/Adafruit_BusIO |
| `firmware/src/core/delegate.h` (from Sming) | — | LGPL-3.0 | © 2015 Skurydin Alexey, Sming — https://github.com/SmingHub/Sming |
| `firmware/src/protocol/aes.h` (based on RadioLib / tiny-AES-c) | — | MIT / Unlicense | Jan Gromeš (RadioLib), kokke (tiny-AES-c) |
| GitHub root certificates (`firmware/certs/github-ca.pem`) | — | public certificates | issuing certificate authorities |

**LGPL components:** the full source code of Haven-io is public in this repository, with the
exact library versions (`firmware/platformio.ini`), so anyone can rebuild and relink the
firmware with a modified version of these libraries, as the LGPL requires.

Used only for the tests on a PC (not in the `.bin` files):

| Component | Version | License | Source |
|---|---|---|---|
| Unity | 2.6.1 | MIT | ThrowTheSwitch — https://github.com/ThrowTheSwitch/Unity |
| gcovr (coverage report, CI only) | latest | BSD-3-Clause | https://github.com/gcovr/gcovr |

## Web interface (in the board's file system)

| Component | Version | License | Copyright / source |
|---|---|---|---|
| Preact | 11.3.0 | MIT | © Jason Miller — https://github.com/preactjs/preact |
| Lucide icons (`lucide-preact`) | 1.96.0 | ISC | © Lucide Contributors — https://github.com/lucide-icons/lucide |
| Plus Jakarta Sans (via `@fontsource-variable/plus-jakarta-sans`) | 5.3.1 | SIL Open Font License 1.1 | © 2020 The Plus Jakarta Sans Project Authors — https://github.com/tokotype/PlusJakartaSans |

Build tools (not shipped): Vite (MIT), Tailwind CSS (MIT), ESLint (MIT), js-yaml 4.3 (MIT, turns `docs/openapi.yaml` into `openapi.json`).

Test tools (not shipped): Vitest 5.1 and @vitest/coverage-v8 5.1 (MIT), jsdom 29.1 (MIT), @testing-library/preact 3.2 (MIT).

## Documentation site (GitHub Pages)

| Component | Version | License | Source |
|---|---|---|---|
| Antora default UI | — | MPL-2.0 | https://gitlab.com/antora/antora-ui-default |
| Antora Lunr extension (search) | 1.0.0-alpha | MPL-2.0 (includes Lunr.js, MIT) | https://gitlab.com/antora/antora-lunr-extension |
| js-yaml (reads `docs/openapi.yaml` while the site is built) | 5.4.3 | MIT | © Vitaly Puzrin — https://github.com/nodeca/js-yaml |
| Mermaid (`docs/supplemental-ui/js/vendor/mermaid.min.js`) | 12.3.0 | MIT | © Knut Sveidqvist — https://github.com/mermaid-js/mermaid |
| Plus Jakarta Sans (`docs/supplemental-ui/font/`) | — | SIL Open Font License 1.1 | © 2020 The Plus Jakarta Sans Project Authors |

Build tool (not shipped): Antora (MPL-2.0).
