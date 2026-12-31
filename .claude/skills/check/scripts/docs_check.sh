#!/usr/bin/env bash
# haven-io: builds the documentation as the CI does, with no warning allowed.
#   bash docs_check.sh [repository root, default: found from this script]
# Antora needs a Git repository as source: the docs are copied into a temporary one, so the
# check also works from a folder that is not a clone. Needs Node and docs/node_modules
# (npm ci in docs/ once).
set -u
ROOT="${1:-$(cd "$(dirname "$0")/../../../.." && pwd)}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

[ -d "$ROOT/docs/node_modules" ] || { echo "run 'npm ci' in docs/ first"; exit 1; }
mkdir -p "$TMP/docs"
(cd "$ROOT/docs" && tar --exclude=node_modules -cf - .) | (cd "$TMP/docs" && tar -xf -)
cd "$TMP" || exit 1
git init -q && git -c core.autocrlf=false add -A && git -c user.email=check@localhost -c user.name=check commit -qm docs
cp -r "$ROOT/docs/node_modules" docs/node_modules
cd docs || exit 1
if npx antora antora-playbook.yml --log-failure-level=warn --to-dir ../site; then
  echo "DOCS OK"
else
  echo "DOCS FAILED"; exit 1
fi
