#!/usr/bin/env bash
# haven-io: writes the SonarQube result (quality gate + main measures) to the GitHub job summary.
# Runs after the analysis, while the Cloudflare Access tunnel (127.0.0.1:9000) is still open.
# Needs SONAR_TOKEN and BRANCH (or PR_NUMBER).
set -euo pipefail
api="http://127.0.0.1:9000/api"
auth=(-s -u "${SONAR_TOKEN}:")
report=.scannerwork/report-task.txt
[ -f "$report" ] || { echo "No $report: analysis did not run"; exit 0; }
task_url=$(grep '^ceTaskUrl=' "$report" | cut -d= -f2- | sed 's|^https\?://[^/]*|http://127.0.0.1:9000|')
# Wait for the server to process the report (at most 5 minutes)
for _ in $(seq 1 60); do
  status=$(curl "${auth[@]}" "$task_url" | jq -r '.task.status')
  case "$status" in SUCCESS|FAILED|CANCELED) break ;; esac
  sleep 5
done
if [ -n "${PR_NUMBER:-}" ]; then scope="pullRequest=${PR_NUMBER}"; else scope="branch=${BRANCH}"; fi
gate=$(curl "${auth[@]}" "$api/qualitygates/project_status?projectKey=haven-io&${scope}" | jq -r '.projectStatus.status')
metrics=bugs,vulnerabilities,security_hotspots,code_smells,coverage,duplicated_lines_density,ncloc
measures=$(curl "${auth[@]}" "$api/measures/component?component=haven-io&${scope}&metricKeys=${metrics}")
value() { echo "$measures" | jq -r --arg m "$1" '(.component.measures[] | select(.metric==$m) | .value) // "-"'; }
case "$gate" in OK) icon="✅ Passed" ;; ERROR) icon="❌ Failed" ;; *) icon="⚪ ${gate}" ;; esac
{
  echo "## SonarQube — Haven-io"
  echo
  echo "**Quality gate:** ${icon} (${scope/=/ })"
  echo
  echo "| Bugs | Vulnerabilities | Security hotspots | Code smells | Coverage | Duplications | Lines of code |"
  echo "|---|---|---|---|---|---|---|"
  echo "| $(value bugs) | $(value vulnerabilities) | $(value security_hotspots) | $(value code_smells) | $(value coverage)% | $(value duplicated_lines_density)% | $(value ncloc) |"
  # New issues (the first 20): what makes the quality gate fail, without opening the server.
  issues=$(curl "${auth[@]}" "$api/issues/search?componentKeys=haven-io&${scope}&resolved=false&inNewCodePeriod=true&ps=20" \
    | jq -r '.issues[]? | "| \(.type) | \(.rule) | `\(.component | sub("^haven-io:"; ""))`:\(.line // "-") | \(.message | gsub("\\|"; "\\|")) |"')
  if [ -n "$issues" ]; then
    echo
    echo "**New issues:**"
    echo
    echo "| Type | Rule | Where | Message |"
    echo "|---|---|---|---|"
    echo "$issues"
  fi
  # Every open issue (old code too, at most 100): bugs and vulnerabilities first.
  open=$(curl "${auth[@]}" "$api/issues/search?componentKeys=haven-io&${scope}&resolved=false&ps=100&s=SEVERITY&asc=false" \
    | jq -r '.issues // [] | sort_by({"VULNERABILITY":0,"BUG":1,"CODE_SMELL":2}[.type] // 3) | .[]
      | "| \(.type) | \(.rule) | `\(.component | sub("^haven-io:"; ""))`:\(.line // "-") | \(.message | gsub("\\|"; "\\|")) |"')
  if [ -n "$open" ]; then
    echo
    echo "<details><summary><b>All open issues</b></summary>"
    echo
    echo "| Type | Rule | Where | Message |"
    echo "|---|---|---|---|"
    echo "$open"
    echo
    echo "</details>"
  fi
  dashboard=$(grep '^dashboardUrl=' "$report" | cut -d= -f2-)
  if [ -n "$dashboard" ]; then
    echo
    echo "[Open the SonarQube dashboard](${dashboard})"
  fi
} >> "$GITHUB_STEP_SUMMARY"
