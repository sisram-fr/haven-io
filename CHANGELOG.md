# Changelog

All notable changes to Haven-io are listed here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), versions: [SemVer](https://semver.org/).

## [Unreleased]

## [0.1.1] - 2026-12-30

Fix release for 0.1.0. Only the web interface changes: update the **filesystem** (`<board>_filesystem.bin`,
*Settings → System*); the firmware is the same as 0.1.0 apart from its version number.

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

[Unreleased]: https://github.com/sisram-fr/haven-io/compare/v0.1.1...develop
[0.1.1]: https://github.com/sisram-fr/haven-io/releases/tag/v0.1.1
[0.1.0]: https://github.com/sisram-fr/haven-io/releases/tag/v0.1.0
