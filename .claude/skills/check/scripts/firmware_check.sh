#!/usr/bin/env bash
# haven-io: firmware checks, as in the CI. Run it in WSL (Ubuntu), from any folder:
#   bash firmware_check.sh [repository root, default: found from this script]
# Builds the 3 boards in a copy under ~ (much faster than /mnt/...), counts the warnings,
# runs the native unit tests and cppcheck. Exit code 0 only when everything passes.
# PIO can point to another PlatformIO (default: ~/.pio-venv/bin/pio).
set -u
ROOT="${1:-$(cd "$(dirname "$0")/../../../.." && pwd)}"
PIO="${PIO:-$HOME/.pio-venv/bin/pio}"
WORK="$HOME/haven-check"
failed=0

rm -rf "$WORK" && mkdir -p "$WORK"
cp -r "$ROOT/platformio.ini" "$ROOT/firmware" "$WORK/"
cd "$WORK" || exit 1

if "$PIO" run > build.log 2>&1; then echo "BUILD OK"; else echo "BUILD FAILED (see $WORK/build.log)"; failed=1; fi
warnings=$(grep -ic warning build.log)
echo "warnings: $warnings"
[ "$warnings" -eq 0 ] || { grep -i warning build.log | head -20; failed=1; }
grep -E "^(HeltecLoraV2ESP32|LilyGoLoraESP32|LilyGoT3S3) |Flash:" build.log

if "$PIO" test -e native > test.log 2>&1; then
  grep -E "test cases" test.log
else
  echo "UNIT TESTS FAILED (see $WORK/test.log)"; grep -E "FAIL|error" test.log | head -20; failed=1
fi

cd firmware || exit 1
if cppcheck --quiet --inline-suppr --std=c++17 --language=c++ -I src -I include -D ARDUINO -D ESP32 \
     --suppress=missingIncludeSystem --error-exitcode=1 src; then
  echo "cppcheck OK"
else
  echo "CPPCHECK FAILED"; failed=1
fi

[ "$failed" -eq 0 ] && echo "ALL FIRMWARE CHECKS PASSED" || echo "SOME FIRMWARE CHECKS FAILED"
exit "$failed"
