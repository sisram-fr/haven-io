#!/usr/bin/env bash
# haven-io: quality gate badge of develop, shown in the READMEs.
# SonarQube is behind Cloudflare Access: GitHub cannot fetch its badge, and its badge route needs a
# badge token that SONAR_TOKEN may not read. After the analysis, while the tunnel (127.0.0.1:9000) is
# still open, the CI reads the quality gate status with SONAR_TOKEN, draws the badge itself and
# pushes it to the "badges" branch (that file only, nothing else).
# Needs SONAR_TOKEN, BRANCH, GITHUB_TOKEN (contents: write) and GITHUB_REPOSITORY.
set -euo pipefail
svg="$RUNNER_TEMP/quality-gate.svg"
status=$(curl -sSf -u "${SONAR_TOKEN}:" \
  "http://127.0.0.1:9000/api/qualitygates/project_status?projectKey=haven-io&branch=${BRANCH}" \
  | jq -r '.projectStatus.status // empty') || status=""
case "$status" in
  OK) text=passed; color="#2e7d32" ;;
  ERROR) text=failed; color="#c62828" ;;
  *) echo "::warning::Quality gate status not available: README badge not updated"; exit 0 ;;
esac
cat > "$svg" <<SVG
<svg xmlns="http://www.w3.org/2000/svg" width="140" height="20" role="img" aria-label="quality gate: ${text}">
  <title>quality gate: ${text}</title>
  <rect width="86" height="20" rx="3" fill="#555"/>
  <rect x="83" width="57" height="20" rx="3" fill="${color}"/>
  <rect x="83" width="6" height="20" fill="${color}"/>
  <g fill="#fff" font-family="Verdana,DejaVu Sans,sans-serif" font-size="11" text-anchor="middle">
    <text x="43" y="14">quality gate</text>
    <text x="111" y="14">${text}</text>
  </g>
</svg>
SVG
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
