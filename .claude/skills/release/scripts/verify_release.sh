#!/usr/bin/env bash
# haven-io: checks a published release (Git Bash or WSL, needs gh logged in):
#   bash verify_release.sh <tag> [repository, default sisram-fr/haven-io]
# Downloads its files into a new empty folder, then checks SHA256SUMS, the build provenance
# attestation of every .bin, and that each firmware carries the tag's version (never "-dev").
# Exit code 0 only when everything passes. The folder is kept (path printed at the end).
set -u
TAG="${1:?usage: verify_release.sh <tag> [owner/repo]}"
REPO="${2:-sisram-fr/haven-io}"
VERSION="${TAG#v}"
DIR="$(mktemp -d)"
failed=0

gh release view "$TAG" -R "$REPO" --json isPrerelease,isDraft,name \
  --jq '"release: \(.name), pre-release: \(.isPrerelease), draft: \(.isDraft)"' || exit 1
gh release download "$TAG" -R "$REPO" -D "$DIR" || exit 1
cd "$DIR" || exit 1

if sha256sum -c SHA256SUMS --ignore-missing --quiet; then echo "SHA256SUMS OK"; else echo "SHA256SUMS FAILED"; failed=1; fi

for f in *.bin; do
  if gh attestation verify "$f" --repo "$REPO" > /dev/null 2>&1; then echo "attestation OK: $f"
  else echo "ATTESTATION FAILED: $f"; failed=1; fi
done

for f in *_firmware.bin; do
  if ! grep -aq -- "$VERSION" "$f"; then echo "VERSION MISSING ($VERSION): $f"; failed=1
  elif grep -aq -- "${VERSION%%-*}-dev" "$f"; then echo "DEV VERSION FOUND: $f"; failed=1
  else echo "version $VERSION: $f"; fi
done

echo "files: $DIR"
[ "$failed" -eq 0 ] && echo "RELEASE $TAG VERIFIED" || echo "RELEASE $TAG HAS PROBLEMS"
exit "$failed"
