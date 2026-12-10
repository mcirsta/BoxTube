#!/bin/bash
# The ARM32 measurement runs (inside WSL). Logs go to build/work/arm/guest-*.log; summarise with summarise.mjs.
# Usage: bash scripts/arm32/measure.sh [main|lifecycle|small]...
#   main       all jobs in a 256 MB guest, instructions counted            (jobs-measure.txt)
#   lifecycle  repeated create/destroy and overlapping runtimes, 256 MB    (jobs-lifecycle.txt)
#   small      the main jobs with 128, 96, 64 and 48 MB of guest RAM       (jobs-small.txt)
set -uo pipefail
cd "$(dirname "$0")/../.."; O=build/work/arm; mkdir -p $O
F="harness/js build/work/latest/player-98ec7f09-main.js build/work/latest/player-98ec7f09-tv.js build/work/latest/player-98ec7f09-tcl.js build/work/arm/att fixtures/2026-12-06/botguard-interpreter.js fixtures/2026-12-06/botguard-challenge.json"
for what in "${@:-main}"; do case "$what" in
  main)      BT_ICOUNT=1 BT_TIMEOUT=3000 bash scripts/arm32/guest.sh scripts/arm32/jobs-measure.txt $F > $O/guest-icount.log 2>&1 ;;
  lifecycle) BT_ICOUNT=1 BT_TIMEOUT=3000 bash scripts/arm32/guest.sh scripts/arm32/jobs-lifecycle.txt $F build/work/arm/win/pre-main.js > $O/guest-lifecycle.log 2>&1 ;;
  small)     for m in 128 96 64 48; do BT_MEM=$m BT_TIMEOUT=900 bash scripts/arm32/guest.sh scripts/arm32/jobs-small.txt $F > $O/guest-mem$m.log 2>&1; done ;;
esac; echo "$what done"; done
