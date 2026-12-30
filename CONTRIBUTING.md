# Contributing to Haven-io

Thanks for your interest! Bug reports, ideas, code, documentation and translations are all welcome.

📖 Full documentation: https://sisram-fr.github.io/haven-io/

## Report a bug or suggest an idea

Open an [issue](https://github.com/sisram-fr/haven-io/issues/new/choose) and pick the matching form.
For a bug, give the board, the firmware version (*Settings → System*) and the log lines around the problem.

**Never paste** the content of `1W.json`, a device key, a password or a token: issues are public.

## Propose a change

1. Fork the repository and create a branch from **`develop`** (the default branch; `main` is the stable branch: it only receives the releases, from `develop`).
2. Make your change (see the rules below).
3. Run the checks (next section).
4. Open a pull request towards `develop` and fill in the checklist.

`develop` only accepts changes through a pull request, once the CI passes: web interface (lint + build),
C++ lint, unit tests and the 3 boards, documentation. Your first pull request waits for a maintainer to start the CI.
SonarQube does not run on pull requests from a fork (it needs the project's secrets): this does not block you.

## Checks to run before sending

From the repository root (PlatformIO, Node.js 20.19 or later):

```shell
pio test -e native                 # unit tests (no board needed, g++ required)
pio run                            # the 3 boards, no warning expected
node .github/scripts/check_openapi.mjs   # needs "npm ci" in docs/ first
cd web && npm ci && npm run lint && npm test && npm run build
cd ../docs && npm ci && npx antora antora-playbook.yml --log-failure-level=warn
```

On Windows, build the LilyGo T3-S3 in WSL or Linux (the compiler command line is too long for Windows).

## Rules of the project

- **Languages**: code, comments, commit messages, pull requests and `CHANGELOG.md` in English.
  The documentation exists in English **and** French (`docs/en`, `docs/fr`, same file names): change both.
  The interface is translated in `web/src/i18n/` (English is the reference; add the key to the 7 languages).
- **Nothing hard-coded, nothing dead**: no device address, key or name written in the code; no commented-out
  code, unused function or branch for absent hardware.
- **Never** put a password, key or token in the code, in `firmware/data/` or in `web/`: everything is public,
  including the `.bin` files. `firmware/data/*.json` stay empty (`{}`).
- **HTTP API**: a route added, removed or changed in `firmware/src/network/web_server.cpp` must be described in
  `docs/openapi.yaml` (the CI checks it).
- **Unit tests**: add one when you change a calculation (position, timing, parsing…).
- **Libraries**: adding or updating one means updating `THIRD-PARTY-LICENSES.md`.
- **Visible change**: add a line to `CHANGELOG.md` (section `[Unreleased]`) and update the documentation.
- **Licence**: the project is under Apache 2.0. In a modified file that comes from the upstream project, keep the
  copyright header. By contributing, you agree that your contribution is published under this licence.
- Do not change the MQTT topics, the Home Assistant identifiers or the format of `1W.json`: installed boards
  would lose their entities or their devices.

More details for maintainers and forks: the *This documentation*, *Putting the fork on GitHub* and
*Following the upstream project* pages of the documentation.
