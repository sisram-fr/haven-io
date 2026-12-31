# Changelog

All notable changes to Haven-io are listed here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versions: [SemVer](https://semver.org/).

## [Unreleased]

### Changed
- Firmware built with Arduino 3.3.12 (ESP-IDF 5.5) and GCC 14.2: official PlatformIO `espressif32@8.0.0` instead of 7.0.1 (Arduino 2.0.17, GCC 8.4). The firmware is smaller than before: LilyGo T3 about 76 % of its partition (83 % before), T3S3 75 % (80 %), Heltec 52 % (57 %).
- Firmware size: the radio path (radio, frames and their AES signature, 1W blinds, frame reception) stays optimised for speed (`-O3`), the rest (web server, MQTT, Home Assistant discovery, screen, console) is optimised for size (`-Os`): about 210 KB saved. No more C++ streams (`std::stringstream`): about 170 KB saved.
- MQTT through espMqttClient 1.7.3 instead of AsyncMqttClient (no longer maintained since 2024). Topics, Home Assistant IDs and messages are unchanged: nothing to redo in Home Assistant.
- MQTT reconnection: when the broker does not answer, the next attempt waits 5 s, then 10, 20, 40 s, then 60 s (before: every 5 s, for hours). It still reconnects at once when Wi-Fi comes back or the MQTT settings are saved.
- After a connection, the Home Assistant discovery is sent at the pace of the network (at most 8 messages waiting) instead of fixed pauses; a message is refused, not queued, while MQTT is offline or the largest free memory block is under 16 KB.
- Firmware code: the MQTT library is used in one file only (`network/mqtt_connection`); the Home Assistant discovery (`network/ha_discovery`), the decoding of received commands (`network/mqtt_command`) and the reconnection rules (`network/mqtt_reconnect_logic`) have no Arduino code and are unit tested (87 tests, 75 before), including the Home Assistant IDs that must never change.
- `GET /api/logs` gives each line with its level and time (`message`, `level`, `time`), like the WebSocket `log` message. The web interface reads the latest lines there once its live link is open; the WebSocket `init` message no longer carries them.
- More free memory on the boards: smaller stacks for the web server and MQTT task (AsyncTCP, 8 KB instead of 16 KB), the radio state machine (4 KB instead of 8 KB) and the screen (6 KB instead of 8 KB), sized from measurements on the LilyGo T3 (about 70 KB free when idle). The blind position task gets 6 KB instead of 4 KB: a moving blind left it only about 600 bytes.

### Fixed
- Reloading the web page could restart the board (out of memory): it sent each of the latest log lines as its own WebSocket message, all prepared at once (about 25 KB for 20 lines).
- Arduino 3: the radio interrupt pins are declared as inputs; a warning was printed from the radio interrupt on every frame.
- An MQTT position that is not a number (`abc`) was read as 0 and closed the blind; it is now refused, like a travel time that is not a positive number.
- Shell scripts keep LF line endings in a Windows checkout (`.gitattributes`): the `/check` and `/release` scripts did not run from a Git clone made on Windows.

## [0.2.0] - 2026-12-31

### Added
- Spanish and Portuguese (Portugal) for the web interface, the setup page and the guest page, and README in both languages (7 languages in all).
- Battery (boards with a battery, LilyGo): power saving when unplugged, on by default (*Settings → Integration → Battery*): screen off after 30 s, deeper Wi-Fi sleep and lower Wi-Fi transmit power; back to normal once plugged in. The CPU and the 868 MHz radio are not changed. New `/api/power` route.
- Home Assistant: *Battery* (%), *Battery Low* (under 20 %, on battery) and *External Power* entities on boards with a battery (`havenio/info/battery`); a low battery is also written to the log.
- **Guest page** (`/guest.html`): a simple page for your guests with only the devices you choose (open, stop, close), grouped by room. No password, but the board opens it only from the home network (same Wi-Fi subnet; never from the setup network, the fallback access point or the Internet). Set it up in the new *Settings → Guests* tab; the choice is kept after an update. New API routes: `/api/guest`, `/api/guest/devices`, `/api/guest/action`.

### Changed
- *Settings → System*: the *Board* card shows the free memory (now, lowest since the start, largest block), also in `/api/info` (`heapFree`, `heapMinFree`, `heapLargestBlock`), to watch fragmentation over long uptimes.
- The live link reconnects after 1, 2, 5 then 10 seconds (instead of every 2 seconds), and at once when you come back to the tab.
- The web interface uses the whole width of the screen; device cards fill as many columns as fit.
- *Settings → System*: the *Backup* card is now under *Update*, next to *Interface password*.
- Device cards: the open / stop / close buttons stay aligned at the bottom of every card, even when a card shows a *Not paired* label.
- The live link indicator (top right) is green with *Live*, or red with *Offline*, instead of a grey dot without text.
- *Settings → System*: labels of the *Board* card aligned with their values; on boards without Wi-Fi firmware update (LilyGo), the firmware field is hidden (the filesystem can still be sent); the *Update* and *Backup* notes are blue (information) instead of amber, and the password reminder at the top is not repeated on this tab.
- *Settings → System*: the credit line of the upstream authors is removed from the *Board* card (the credits stay in the README, `NOTICE.md` and the documentation).
- The Ko-fi *Support* link moved to the header (top right); the footer of the interface is now a single line, fixed at the bottom of the screen (except on a phone, where the tab bar is), and every *Settings* tab fits on a computer screen without scrolling (password fields side by side, tighter spacing).

### Fixed
- *Settings → Network* showed DHCP on and the default time server even when a fixed address or another server was saved: saving the tab again switched the board back to DHCP. The saved settings are now sent back.
- Truncated 2W radio frames (pairing, key transfer, challenge, name, status) are ignored with a warning instead of being handled with empty data.
- The Wi-Fi scan (*Settings → Network* and the setup page) runs in the background: before, it blocked the web server, the WebSocket and MQTT for up to 5 seconds and could restart the board (watchdog). `/api/wifi-scan` answers `scanning: true` until the list is ready.
- The web password is read and changed under a lock: changing it with `webPass` on the USB console during a web request could crash the board.
- Backup restore: one upload at a time (a second one gets `409`), and a request can only restore the file it sent itself. Before, two uploads at once (two tabs) shared the same temporary file.

### Security
- Any web address containing `..` is refused, also on the setup network: such a path could have read a file of the board, such as the device keys.

### Fixed (found while testing 0.2.0-rc.1)
- A board plugged in (USB) with its battery near full was taken as running on battery: power saving turned the screen off and lowered the Wi-Fi power, and Home Assistant showed "External power" off. The board now takes itself as plugged in until the battery voltage clearly drops (`core/power_source`, tested on the PC). The screen line "Charging" is now "Plugged in".
- Screen: a closed blind showed `0% closed`, which read as "not closed at all". It now shows `closed`, `open`, or how much it is open (`45% open`, as in Home Assistant).
- Web interface and guest page: a closed blind shows "Closed" instead of "0 % open", an open one "Open" (in the 7 languages).

### New in 0.2.0-rc.3
- Screen page control from the web interface (*Settings → Integration → OLED screen*): previous page, next page, hold on a page, loop the pages again, and the page shown ("Page 2/5 · Status"). New `/api/display/page` route; `/api/display` also gives the page shown. Not saved: after a restart, the pages loop again.
- Renaming a remote from the web interface did nothing ([#10](https://github.com/sisram-fr/haven-io/issues/10)), as in 0.1.1.
- Web interface code cleaned up for SonarQube (no change for the user): "busy" states start empty instead of `null`, no nested `? :`, simpler blind settings save and demo server, `Number.parseInt`. Dutch password labels marked as labels (false "hard-coded password").
- Web tests: Devices page (blind orders and settings, remotes), screen switch, syslog, Wi-Fi signal bars and scan error (49 tests).
- CI: the SonarQube summary lists every open issue (bugs, vulnerabilities, code smells), not only the new ones.
- READMEs: SonarQube quality gate badge of `develop`. SonarQube is not reachable from GitHub (Cloudflare Access): the CI downloads the badge with `SONAR_TOKEN` and pushes it to the `badges` branch.
- SonarQube issues left on `develop` closed: un-awaited promises marked `void` (6 bugs); the board's `http://` address, example addresses in empty fields and demo data marked as accepted, with the reason (2 vulnerabilities, 13 code smells).
- Badge: the CI asks SonarQube for the project's badge token (the badge route ignores `SONAR_TOKEN`, which gave "Project has not been found"), and never publishes an error badge.

### New in 0.2.0-rc.4

#### Security
Fixes from an outside security review of 0.2.0-rc.3.
- File uploads (`/api/firmware`, `/api/filesystem`, backups) are checked (password, `X-Haven-Request`, local name, not from the setup network) as soon as their first part arrives. Before, the check ran only once the whole file was received: anyone on the network could overwrite the filesystem (and lose every blind key) without the password. Only one firmware or filesystem upload at a time.
- Setup network: once a web password is set, the Wi-Fi API asks for it there too. Before, someone nearby could make the board lose the home Wi-Fi, then move it to their own network.
- Digest login checked by the board: a nonce it gave (10 minutes), each request counter once, the signed path must be the path asked. Before, one captured request could be sent again forever, for any address. Basic authentication is refused.
- Changing or removing the web password asks for the current one (*Settings → System*, `currentPassword` in `/api/security`).
- 2W discovery answers (0x2B) are kept only for 2 minutes after a discovery started on the board, only when complete, at most 32 devices, and the file is written only when it changes. Before, anyone with an 868 MHz transmitter could fill the memory and wear the flash.
- Release: actions pinned by commit and Python tools by version (Dependabot keeps them current), publishing in its own job (the only one that may write), `SHA256SUMS` and a build provenance attestation with each release.
- No internal address or name in the SonarQube action.

#### Fixed
- New-version check failed on every board (`X509 - Certificate verification failed`): GitHub now uses Let's Encrypt certificates. The Heltec firmware trusts the ISRG Root X1 and X2 roots as well as Sectigo, and checks only once its clock is set and with enough free memory.
- LilyGo T3 and T3S3: the board no longer reaches GitHub itself. A successful HTTPS request needed up to 100 KB of memory, and the board restarted for lack of it. The web page now asks GitHub and compares the versions (*Settings → System → Update*); the Home Assistant entity shows only the installed version on these boards. About 190 KB of flash freed.
- Error answers of the JSON API (wrong current password, invalid value…) were replaced by an empty `200 {}`: the refusal happened, but the page showed a success.
- MQTT: a command sent while the board was offline (Wi-Fi or power cut) was run when it came back, maybe hours later: blinds are no longer announced with `"retain": true`, and kept commands are ignored.
- Restoring a wrong file (for example the remotes file in the blinds slot) no longer loses every blind: the old file stays until the new one gives at least one valid device. Same for the remotes file.
- `sysTable.json` and `RemoteMap.json` are written through a temporary file, like `1W.json`: a power cut while writing no longer loses them.
- Home Assistant could keep 99 % for an open blind: the final position is now always sent when the blind stops.
- Radio: a frame received just as a send started could cut its long wake-up preamble (an order that sometimes did nothing). The receive side now waits for the send lock and the radio is in standby before a send starts; only the "packet sent" signal ends a send.
- Fallback network settings are kept in range (1 to 20 retries, 30 to 3600 s): 0 boot retries opened the setup network at every start.

#### Changed
- *Settings → System → Update* shows the latest published version, with a *What's new* link, and says when it is newer than the installed one. The page asks GitHub itself on every board; on the Heltec board, the board's own check (which feeds Home Assistant) is shown when the browser has no Internet access.
- `1W.json` is no longer rewritten at each order (the sequence is already saved in NVS); it is written when the pairing changes, when the blind stops, and before a backup download.
- At most 16 orders wait for the radio; more are refused and logged.
- `mode3` console command removed: it sent "open", not the light or up/down command of a real remote.
- The time an order takes in the web or MQTT task is written to the serial port.
- 1W blinds: the rules (what each button does to the blind, its radio value, the frame shape, arrival at the target, the Home Assistant state, when to publish or save the position) are moved from `devices/remote_1w.cpp` to `devices/remote_1w_logic`, tested on the PC. Same behaviour.
- README badge drawn by the CI from the quality gate status read with `SONAR_TOKEN`: SonarQube refused it the badge token (403), so the badge still showed "Project has not been found".

#### Tests
- Firmware: 37 more unit tests (75): radio frames as text, discovered objects, devices heard, remote map and system table files (fake file system in memory), screen text scrolling, radio send time of the last hour, rules of the 1W blinds, web request rules, Digest login, files written without loss, discovery window, fallback settings range.
- Web interface: Log page, setup form checks, file upload and download, current password, new-version check (67 tests).
- SonarQube coverage: files that only compute are counted even in `radio/` and `display/` (`tx_airtime`, `page_picker`, `text_scroller`); 2W devices (`other_2w`, `cozy_2w`, real radio exchanges), `iohc_device` (reads the MAC address) and the hardware part of `remote_1w` are excluded, with the reason.

### Fixed (found while testing 0.2.0-rc.4)
- The 0.2.0-rc.4 files called themselves `0.2.0-dev`: the release build no longer received the tag name. The release workflow now checks the number of every built firmware.

### Tests
- Unit tests on the PC for the power saving decisions, the background Wi-Fi scan and the "one backup upload at a time" rule (35 firmware tests, with the "plugged in or on battery" estimate). This logic now lives in small files without hardware (`core/power_save_logic`, `network/wifi_scan_logic`, `network/backup_upload_guard`, `core/power_source`).
- Web interface tests with Vitest against a fake board (`npm test` in `web/`): API access, background Wi-Fi scan, translations of the 7 languages, live link reconnection, Settings cards, guest and setup pages. They run in the CI.
- Test coverage (firmware and web interface) is measured in the CI and sent to SonarQube; code that only drives the hardware is left out of the measure (`sonar-project.properties`).

### Documentation
- Hardware page: new "Where to buy" section (shop links and USB port of each supported board), and more boards listed as not working (SX1262: Heltec V4, Heltec Wireless Tracker, LilyGo T3S3 SX1262 variant).

## [0.1.1] - 2026-12-30

Fix release for 0.1.0, from the `release/0.1.x` branch. Only the web interface changes: update the **filesystem**
(`<board>_filesystem.bin`, *Settings → System*); the firmware is the same as 0.1.0 apart from its version number.

### Fixed
- Renaming a remote from the web interface did nothing ([#10](https://github.com/sisram-fr/haven-io/issues/10)):
  the interface sent the name without the remote's address, which the board expects first
  (`editRemote <address> <name>`). Inherited from the original project.

## [0.1.0] - 2026-12-26

First release of **Haven-io** (a sqidram product), an io-homecontrol gateway (Somfy, Velux… shutters, windows and blinds)
on an ESP32 board with an SX1276 868 MHz radio, controlled from a web interface and from Home Assistant (MQTT).
It is reworked from [rspaargaren/iohomecontrol](https://github.com/rspaargaren/iohomecontrol) (MiOpen.IO),
itself based on the work of cridp and Velocet. Thanks to them.

**Boards**: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1, LilyGo T3-S3.
For each board, this release has a full image (`<board>.bin`, for the first install over USB) and separate
firmware (`<board>_firmware.bin`) and filesystem (`<board>_filesystem.bin`) files for updates.
See the [installation guide](https://sisram-fr.github.io/haven-io/haven-io/en/installation.html).

> **Coming from rspaargaren/iohomecontrol (MiOpen.IO)?** Haven-io is a new project: its MQTT topics (`havenio/…`)
> and Home Assistant identifiers are new, so Home Assistant creates new entities. Download a backup of your
> devices (`1W.json`, `RemoteMap.json`) from the old interface before installing, and keep it private: it holds the device keys.

### Highlights
- **New web interface**: 5 languages (English, French, German, Dutch, Italian), light and dark themes, works on a phone and without Internet. Each motorised device (shutter, window, blind, awning…) has its card with its position and open / stop / close buttons.
- **Wi-Fi setup portal**: on first start, the board opens the `haven-io-setup` network; you choose your Wi-Fi and the web interface password there.
- **Home Assistant**, discovered automatically:
  - each device with its type (shutter, window, awning…) and a suggested room, chosen in the web interface;
  - separate opening and closing times, for a more accurate position;
  - one device per physical remote, with a *Button* event (open, close, stop…) to start any automation, and a *Signal* sensor;
  - a gateway with its model, MAC address, link to the interface, a *Firmware* update entity and radio diagnostics (*Scan 2W*, *Discovered devices*, *Unknown devices*, *Radio send time*);
  - everything shows as unavailable when the board is off, and comes back by itself when Home Assistant restarts.
- **OLED screen**: pages shown in turn (all devices, Wi-Fi / MQTT / battery status, signal of each remote heard, one page per device and per remote); battery level on the LilyGo T3 and T3-S3.
- **Documentation** in English and French: https://sisram-fr.github.io/haven-io/, with a reference of the HTTP API generated from an OpenAPI file. The board serves the same description at `/openapi.json` (*Settings → System*).

### Security
- Web interface password (Digest authentication), chosen at the first installation and never replaceable from the open setup network; a board without one shows a reminder.
- The web API refuses requests from other websites (required `X-Haven-Request` header) and answers only to a local address or name.
- Device keys are no longer sent to Home Assistant, and the MQTT password is never sent back by the interface.
- Too long addresses, keys, radio frames or MQTT commands can no longer write outside their memory; a damaged backup file is refused instead of replacing the current list.

### Changed
- MQTT topics start with `havenio/` and Home Assistant identifiers with `havenio_`. The `havenio/<id>/absolute/set` topic never worked and is removed: use `position/set` (100 = open).
- Each board has its own 2W address, taken from its MAC address (before: the same address for every board). Heaters are kept in `Cozy2W.json` and managed with `new2W`, `del2W`, `list2W`.
- Radio scans (`discovery`, `discover28`, `scanMode`) are refused above 1 % of radio send time over one hour (868 MHz rule); orders to the devices are never blocked.
- Version numbers (`0.1.0`); every board checks for new releases, the LilyGo boards too (they are still updated over USB).
- Console: `scanMode <address>` and `mode4 <device> 2` take their target as an argument (before: addresses of the original author's devices, written in the code); `setTemp` accepts 0 or 7.0 to 28.0 °C.

### Fixed
- Home Assistant: no more doubled names, the Wi-Fi signal unit is declared, the travel time follows changes made in the interface, the *Remove* button and the *IOHC Frame* sensor are disabled by default.
- Position commands without a percentage no longer send the device to 0 %; console commands without their argument no longer restart the board; a console line ending with only `LF` or `CR` is no longer cut.
- `setTemp` above 25.5 °C sent a wrong temperature; 2W frames on MQTT had `from` and `to` swapped; `REQUIRE_MINIMUM_WPA2_PSK` accepted WPA1.
- The `<name>.local` address and the screen now use the name chosen in *Settings → Network*.
- MQTT: each device was subscribed twice (a command could run twice); the MQTT user and password can now be removed.
- A backup restored on a new board moves each device's command counter 16 steps forward, so the devices accept the next order.
- Frames sent by the board and heard back are no longer shown as other devices.
- Stability: tasks running at the same time no longer read the device list or the MQTT settings while they change; the main loop no longer keeps a processor core at 100 %; memory leak when sending over the radio; the discovered device file got damaged on the second discovery.
- Log: each line keeps the real time it was written.

### For contributors
- Project reorganised (`firmware/`, `web/`, `docs/`, `platformio.ini` at the root), code and comments in English, unused code removed (about 22 KB).
- Checks on every push: ESLint, cppcheck, 21 unit tests, the 3 boards without warnings, documentation, SonarQube; the OpenAPI file must match the firmware routes.
- Releases are published from a `v*` tag after the whole CI, with the text of this file.
- `CONTRIBUTING.md`, issue forms and a pull request checklist; `develop` accepts changes through pull requests once the CI passes.
- `NOTICE.md` (credits and changes) and `THIRD-PARTY-LICENSES.md` are attached to each release.

[Unreleased]: https://github.com/sisram-fr/haven-io/compare/v0.2.0-rc.3...develop
[0.2.0]: https://github.com/sisram-fr/haven-io/compare/v0.1.0...v0.2.0-rc.3
[0.1.1]: https://github.com/sisram-fr/haven-io/releases/tag/v0.1.1
[0.1.0]: https://github.com/sisram-fr/haven-io/releases/tag/v0.1.0
