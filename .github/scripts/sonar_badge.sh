#!/usr/bin/env bash
# haven-io: quality gate badge of develop, shown in the READMEs.
# SonarQube is behind Cloudflare Access: GitHub cannot fetch its badge. After the analysis, while the
# tunnel (127.0.0.1:9000) is still open, the CI asks SonarQube for the badge token with SONAR_TOKEN (none
# in the repository), downloads the badge and pushes it to the "badges" branch (that file only, nothing else).
# Needs SONAR_TOKEN, BRANCH, GITHUB_TOKEN (contents: write) and GITHUB_REPOSITORY.
set -euo pipefail
sonar=http://127.0.0.1:9000
svg="$RUNNER_TEMP/quality-gate.svg"
# The badge route of a private project ignores SONAR_TOKEN: it wants the project's badge token in
# the URL. SONAR_TOKEN may read it; it stays on the runner (masked in the log).
badge_token=$(curl -sSf -u "${SONAR_TOKEN}:" "$sonar/api/project_badges/token?project=haven-io" | jq -r '.token // empty') || badge_token=""
if [ -z "$badge_token" ]; then
  echo "::warning::No SonarQube badge token (SONAR_TOKEN needs the Browse permission): README badge not updated"
  exit 0
fi
echo "::add-mask::$badge_token"
if ! curl -sSf -o "$svg" "$sonar/api/project_badges/quality_gate?project=haven-io&branch=${BRANCH}&token=${badge_token}" \
    || ! grep -q '<svg' "$svg" || grep -qi 'not been found\|not found' "$svg"; then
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
