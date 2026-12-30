#!/usr/bin/env bash
# haven-io: quality gate badge of develop, shown in the READMEs.
# SonarQube is behind Cloudflare Access: GitHub cannot fetch its badge. After the analysis, while the
# tunnel (127.0.0.1:9000) is still open, the CI downloads the badge with SONAR_TOKEN (no badge token
# in the repository) and pushes it to the "badges" branch (that file only, nothing else).
# Needs SONAR_TOKEN, BRANCH, GITHUB_TOKEN (contents: write) and GITHUB_REPOSITORY.
set -euo pipefail
svg="$RUNNER_TEMP/quality-gate.svg"
if ! curl -sSf -u "${SONAR_TOKEN}:" -o "$svg" \
    "http://127.0.0.1:9000/api/project_badges/quality_gate?project=haven-io&branch=${BRANCH}" \
    || ! grep -q '<svg' "$svg"; then
  echo "::warning::Quality gate badge not available: README badge not updated"
  exit 0
fi
dir="$RUNNER_TEMP/badges"
git init -q "$dir"
cd "$dir"
git remote add origin "https://x-access-token:${GITHUB_TOKEN}@github.com/${GITHUB_REPOSITORY}.git"
# The branch holds only the badge: created on the first run, without history from the code.
if git fetch -q --depth 1 origin badges 2>/dev/null; then
  git checkout -q -b badges FETCH_HEAD
else
  git checkout -q --orphan badges
fi
cp "$svg" quality-gate.svg
git add quality-gate.svg
if git diff --cached --quiet; then
  echo "Badge unchanged"
  exit 0
fi
git -c user.name="github-actions[bot]" -c user.email="41898282+github-actions[bot]@users.noreply.github.com" \
  commit -q -m "Update the quality gate badge"
git push -q origin badges
echo "Badge updated"
