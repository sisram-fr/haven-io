# Changelog

All notable changes to Haven-io are listed here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versions: [SemVer](https://semver.org/).

## [Unreleased]

First version of **Haven-io** (a sqidram product), reworked from [rspaargaren/iohomecontrol](https://github.com/rspaargaren/iohomecontrol)
(MiOpen.IO), itself based on the work of cridp and Velocet.

### Security
- Web API protected against CSRF: every change must carry the `X-Haven-Request` header (sent by the interface).
- Web API and `/ws` answer only to an IP address or a local name (DNS rebinding); `/ws` only from the board's own page.
- Web interface password, checked with Digest authentication: chosen on the setup page at the first installation (8 to 64 characters, required there, and never replaceable from that open network), changed in Settings → System or with `webPass` on the USB console. A board without one shows a reminder at the top of every page.
- Blind keys are no longer published in the Home Assistant discovery (`serial_number`); `GET /api/mqtt` no longer sends the MQTT password back.
- Hex parsing bounded by the destination size: a too long address or key can no longer overwrite memory; invalid `1W.json` and `RemoteMap.json` entries are skipped.
- Received radio frames bounded by the 32-byte buffer; MQTT commands longer than 64 bytes or split into parts are ignored (no more stack array sized by the network).

### Added
- Rewritten web interface (Preact + Tailwind) in the sqidram style: dark theme, 5 complete languages (English, French, German, Dutch, Italian), phone-friendly menu, works without Internet.
- Home-made Wi-Fi setup portal (`haven-io-setup` network), instead of WiFiManager.
- Unit tests, run without a board (encryption, 1W signature, blind position).
- Full documentation in English and French (Antora); English is the default language.
- Contributing: `CONTRIBUTING.md` (rules and checks), issue forms (bug, idea) and a pull request checklist; the READMEs link to it. The `develop` branch is protected (pull request with the CI passing, no force push or deletion; administrators bypass), `master` is read-only, and release tags (`v*`) can only be created by maintainers and never moved or deleted.
- OpenAPI 3.1 description of the HTTP API (`docs/openapi.yaml`, 30 operations). The documentation gets a generated "API reference" page (EN + FR, Antora extension `docs/extensions/openapi-pages.js`) and the file itself to download; the CI checks that it lists exactly the routes of the firmware and the version of `firmware/VERSION`. The board serves it too, as `/openapi.json` (about 4.5 KB in the filesystem, nothing in the firmware), linked from Settings → System.
- Release workflow: runs the whole CI first, checks that the tag matches `firmware/VERSION`, takes the release text from the matching `CHANGELOG.md` section (`.github/scripts/release_notes.sh`); a `v0.1.0-rc.1` tag makes a pre-release. The manual run with an automatic number and the GitHub changelog generator are removed.
- Donation link (Ko-fi) in the web interface footer, the documentation footer, the READMEs and the GitHub "Sponsor" button (`.github/FUNDING.yml`).
- Web interface: the devices are no longer all called "blinds" (they can be windows, awnings, garage doors…): "Motorised devices", "New device", "Linked devices"… in the 5 languages. The settings dialog is titled with the device name ("Settings: Velux Etage"), is wider with two columns on a large screen, and its travel time fields are "Opening time" / "Closing time".
- Web interface and setup portal: until the light / dark button is used, the theme follows the device setting (before: always dark).
- Documentation site: light and dark themes, with a sun / moon button in the header; the system setting is used until the visitor chooses, and the choice is remembered. Diagrams are drawn again in the colours of the theme.
- Short README in 5 languages (English, French, German, Dutch, Italian): description, requirements, how to contribute; it links to the documentation on GitHub Pages.
- Fake board server to test the interface without hardware (`npm run mock` in `web/`).
- Automatic checks (GitHub Actions) on every push: lint (ESLint for the web, cppcheck for the C++), unit tests, web interface, 3 boards and documentation.
- SonarQube analysis in the CI, with the cppcheck and clang-tidy reports (sonar-cxx plugin) and a result page in each run's summary.
- clang-tidy configuration (`.clang-tidy`): bugs, security, performance and static-analyzer checks only.
- `NOTICE.md` (credits and changes) and `THIRD-PARTY-LICENSES.md` (licences of the libraries used), also attached to each release.
- Automatic publication of the documentation on GitHub Pages (https://sisram-fr.github.io/haven-io/).
- OLED screen: information pages shown in turn every 5 seconds: all blinds (position, moving arrow), status (Wi-Fi, MQTT, battery level and an estimate of charging on the LilyGo T3 and T3S3), radio signal of each remote heard (dBm, how long ago), then one page per blind (address, position, travel time, remotes) and per remote (address, signal, last button, linked blinds). Radio events still show for 8 seconds. Accented names are shown correctly. The moving-logo screensaver is replaced by a 1-2 pixel shift of the picture (burn-in).
- Battery measurement on the LilyGo T3 (GPIO 35) and T3S3 (GPIO 1); signal level (`rssi`, dBm) of every received frame, also in the MQTT frame message.
- Blind *Type* (roller shutter, blind, shade, awning, window…) and *Room* in the blind settings of the web interface (`type1W`, `room1W` on the console, `device_class` and `area` in `1W.json`): Home Assistant gets the right cover class (icon, voice commands) and a suggested area for new blinds. Default type: roller shutter.
- Home Assistant: each remote linked in `RemoteMap.json` is a device with a *Button* event entity (`open`, `close`, `stop`, `vent`, `force`, once per press, topic `havenio/remote/<id>/event`), to trigger any automation from a physical remote.
- Home Assistant: the gateway card shows the board model, the MAC address and a link to the web interface.
- Separate opening and closing times for each blind (web interface, `time1W <blind> <opening> [closing]`, *Opening time* / *Closing time* numbers in Home Assistant, `travel_time_down` in `1W.json`): a more accurate position for blinds that go down faster than up. Old files keep one time for both ways.
- Home Assistant restart: the board listens to `homeassistant/status` and publishes all its entities and states again when Home Assistant comes back online.
- Home Assistant radio diagnostics on the gateway: *Scan 2W* button (2W discovery) with a *Discovered devices* sensor, *Unknown devices* sensor (io-homecontrol devices heard that are not known: address, signal, last button, when), *Radio send time* sensor (share of the last hour), and a *Signal* sensor (dBm) on each linked remote.
- Radio send time counted over the last hour: `discovery`, `discover28` and `scanMode` are refused above `TX_AIRTIME_LIMIT_PERCENT` (1 %, 868 MHz duty cycle); commands to the blinds always go.
- Log: each line keeps the real time it was written (NTP clock), shown on the *Log* page (before: the time the page received it, wrong for the lines kept from before).

### Changed
- Project reorganised: `firmware/` (code sorted by theme), `web/`, `docs/`; `platformio.ini` at the root, to open the project directly in VS Code or CLion.
- MQTT topics `havenio/…` and Home Assistant IDs `havenio_…` (set in `firmware/include/user_config.h`).
- Product name **Haven-io** and its logo (the sqidram symbol turned into a house), in the interface, the docs and on the board's screen; the sqidram brand stays in the footer.
- Credits of the original authors: in the README, the documentation and *Settings → System* (no longer in the footer).
- Firmware version: a real number kept in `firmware/VERSION` (first: `0.1.0`); local builds show it followed by `-dev`, release builds take the tag (`v0.1.0` gives `0.1.0`). Before, every build outside a release said `DEV`. The version is now set by a PlatformIO script (`firmware/scripts/firmware_version.py`), so it also works when building on Windows.
- New-version check: on every board (the LilyGo T3 and T3S3 too, about 170 KB more; they are still updated over USB) and on dev builds; versions are compared by number (`0.1.10` is newer than `0.1.9`).
- Home Assistant: one *Firmware* update entity (installed version, latest release, link, reason when the check fails) replaces the *Latest Firmware Version* sensor and the *Firmware Update Available* binary sensor, which the board removes from Home Assistant.
- Code comments, file headers, commit messages and GitHub Actions in English.
- Web interface: English is the reference and fallback language (before: French); the browser language is still used when it is one of the 5 languages.
- Code quality (audit): duplicated code grouped (blind search by address, MQTT topic handling, 2W reply addresses, LED blink, fallback network defaults now in `user_config.h`), compiler warnings enabled (`-Wall -Wextra`) for the project code, `IRAM_ATTR` kept only on the radio interrupt, comments rewritten (no more pasted radio logs or descriptions of parameters that do not exist), 2 more unit tests (MQTT topics).
- Web interface: a new log line only redraws the *Log* screen (before: the whole interface); the level of a message from the board is read from its English words only.
- Architecture (audit): one log API with a level (`logDebug`, `logInfo`, `logWarning`, `logError`), used by the whole firmware instead of 5 mixed ways (`Serial.printf`, `printf`, `ESP_LOGx`, `addLogMessage`…). The level goes to the web page (`level` in the WebSocket `log` message) and to syslog (severity); keys are only printed on the USB serial port. Radio frames are formatted once (`decode()` returns the text; the second copy `decodeToString()` is removed).
- Architecture (audit): console commands kept in a `std::vector` (before: C array of 100 entries allocated with `malloc`); the 6 shared objects (radio, 1W blinds, remote map, 2W devices, system table) are created once even when two tasks ask at the same time.
- Console: the short answers of commands (usage, errors, results) also appear on the *Log* page.

### Removed
- Never-used code (about 22 KB less firmware): `discover2A` replay of a frame recorded at the original author's home, `fake0` and `ack` commands, `Other2W.json` file, code for the CC1101 radio and the ESP8266, CRC computation (done by the radio chip), test keys, never-read frame fields (`delayed`: the delay "to leave time to answer" never existed), never-called timer, radio and syslog functions, commented-out settings in `platformio.ini`.
- Unused macros (`BOARD_MODEL`, `IOHC_*_MAX_PACKETS`, `wifi_ssid`, `PORTAL_TIMEOUT`…), the ESP8266 serial speed branch, commented-out code, and the `havenio/<id>/absolute/set` MQTT topic: it was documented but never subscribed, so it never worked (`position/set` does the same, with 100 = open).

### Fixed
- Home Assistant: no more doubled names ("Volet Salon Volet Salon"): the cover has no name of its own (`null`) and the other entities of a blind are named "Pair", "Add", "Remove", "Travel time"; the buttons and the travel time are in the *Configuration* section, the radio log and frame sensor in *Diagnostic*; the Wi-Fi signal and free memory keep long-term statistics (`state_class`); the frame sensor state is the button or command only (a state is limited to 255 characters). The entity IDs do not change.
- Home Assistant no longer warns at every start about the Wi-Fi signal sensor: its discovery now declares the `dBm` unit.
- Home Assistant: the *Remove* (unpair) button of a blind is disabled by default for new blinds, so it is not pressed by mistake.
- Home Assistant: the *IOHC Frame* sensor is disabled by default for new installations (it changed on every frame and repeats the *IOHC Radio Log* event entity).
- Frames sent by the board itself and heard back (its 2W address or the 1W address of one of its blinds) are ignored: they no longer show up as other devices.
- Home Assistant kept the old travel time after a change from the web interface or the console: it is now published again.
- Home Assistant: the buttons, travel times and gateway sensors (frame, IP, Wi-Fi, memory) now become unavailable when the board is gone, like the blinds (before: they kept their last value).
- Backup restored on a new board: the command counter of each blind is moved 16 steps forward, in case the backup is older than the last command the blind received.
- When the file system is missing (board flashed without it), the screen now shows "No file system" and the serial console says how to fix it (before: the board stopped silently).
- USB console: a line ending with only `LF` or only `CR` lost its last characters (`help` became `hel` and was unknown); two spaces between words gave an empty argument.
- Serial port: two tasks writing at the same time no longer mix their lines; no more false "does not exist" errors when the firmware checks its own files or serves the web page (the main page is opened by its `.gz` name and the font is now compressed too, like the other files).
- Bugs found by the code audit:
  - `setTemp`: from 25.6 °C the temperature wrapped (28.0 was sent as 2.4); it is now sent on 2 bytes, and only 0 or 7.0 to 28.0 is accepted;
  - 2W frames published on MQTT: `from` and `to` were swapped;
  - `REQUIRE_MINIMUM_WPA2_PSK` accepted WPA1: it now requires WPA2 as its name says (a router still in WPA1 only is refused);
  - `mode4` chose its variant from the last byte of the address (a remote of the original author): the second variant is now asked with `mode4 <blind> 2`;
  - the `<name>.local` address and the screen ignored the name chosen in *Settings → Network*: they now use it;
  - backup restore wrote straight over `1W.json` / `RemoteMap.json`: the file is now checked first (JSON, 32 KB at most), a wrong one is refused and the current list kept;
  - MQTT user and password could not be removed: an empty user removes it, *Remove the password* (or `mqttPass` alone) removes the password;
  - each blind was subscribed twice on MQTT (its own topics plus the `havenio/+/…` wildcards): depending on the broker, a command could be run twice.
- Tasks running at the same time (code audit):
  - the list of blinds is protected by a lock: web, MQTT, console, radio and the position tracker no longer read it while another task changes it;
  - MQTT settings (server, user, password, client ID, discovery topic) are changed under a lock, and only the MQTT task reconfigures and reconnects the client (before: the console, the web interface and the Wi-Fi task did it themselves, while the client was using the old values);
  - the USB console runs in its own task: a long command no longer delays the timers, among them the one that sends radio frames;
  - console and web commands go through one entry point (`Cmd::execute`), one at a time;
  - the whole radio send cycle (queue, frame being sent, writes to the radio) runs under one lock.
- Commands without their argument no longer restart the board: `cat`, `rm`, `editRemote` with only an address. `position` and `absolute` without a percentage are refused (before: the blind went to 0 %).
- 2W devices: no more hard-coded address. Each board has its own 2W address, taken from its MAC address (before: `BA11AD`, the same for all); the name sent is `GATEWAY_NAME` (before: "MY_GATEWAY"). Heaters are kept in `Cozy2W.json` (shipped empty) and managed with `new2W`, `del2W`, `list2W`; their commands take an optional address. `getName`, `custom` and `custom60` take the address of the target device.
- Discovered devices: `discovered` command (in the *Log*). The `sysTable.json` file got damaged on the 2nd discovery (appended instead of replaced).
- The main loop kept a processor core at 100%: it now pauses for 10 ms.
- Radio: no more serial message on every state change (it slowed down reception).
- MQTT library (HeMan fork) pinned to an exact commit: the build no longer changes when that repository moves.
- Unknown blind in a command: reported in the *Log* (before: serial port only).
- `scanMode` command: it targeted the address of a device of the original author, written in the code; it now takes the address to test (`scanMode 1a2b3c`). The `scanDump` result is also shown in the web interface *Log* (before: USB cable only).
- Uptime: the day abbreviation now follows the interface language (it stayed "j" everywhere).
- Reading saved objects: a too-long text in the file can no longer write outside the reserved memory.
- OLED screen: the name of an unknown remote could be shown garbled (text read after it was destroyed).
- Memory leak when sending over the radio, stability of the live connection, MQTT and the log (fixes from djbenbe).
- Documentation: MQTT cover states (`OPEN`/`CLOSE`, not `open`/`closed`), missing `travel_time` and `info/*` topics, missing `/api/reboot` endpoint.
