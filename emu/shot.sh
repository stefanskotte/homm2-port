#!/bin/bash
# Request a screenshot from a running patched WinUAE started with UAE_SCREENSHOT_DIR=<dir>.
# Usage: emu/shot.sh <dir>   prints the PNG path (waits up to 10 s).
dir=${1:?usage: shot.sh <dir>}
rm -f "$dir/shot.done"
touch "$dir/shot.req" || exit 1
for _ in $(seq 1 100); do
  if [ -s "$dir/shot.done" ]; then
    echo "$dir/$(head -n1 "$dir/shot.done")"
    exit 0
  fi
  sleep 0.1
done
echo "shot.sh: no shot.done after 10 s (emulator not running with UAE_SCREENSHOT_DIR=$dir, or stalled)" >&2
rm -f "$dir/shot.req"
exit 1
