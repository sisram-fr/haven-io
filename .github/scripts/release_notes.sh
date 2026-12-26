#!/usr/bin/env bash
# haven-io: prints the CHANGELOG.md section of one version ("## [0.1.0] - 2027-01-10"),
# without its heading, up to the next "## [" heading. Fails when the section is missing or empty.
# Usage: release_notes.sh <version> [changelog]   (version without its leading "v")
set -euo pipefail
version="$1"
file="${2:-CHANGELOG.md}"
notes=$(awk -v v="$version" '
  /^## \[/ { if (found) exit; if (index($0, "## [" v "]") == 1) { found = 1; next } }
  found { print }
' "$file")
if [ -z "$(printf '%s' "$notes" | tr -d '[:space:]')" ]; then
  echo "No \"## [$version]\" section in $file: rename [Unreleased] to [$version] - <date> before tagging." >&2
  exit 1
fi
printf '%s\n' "$notes"
