# Changelog

All notable changes to Haven-io are listed here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versions: [SemVer](https://semver.org/).

## [Unreleased]

### Changed
- README badge drawn by the CI from the quality gate status read with `SONAR_TOKEN`: SonarQube refused it the badge token (403), so the badge still showed "Project has not been found".

## [0.2.0] - 2026-12-30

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
