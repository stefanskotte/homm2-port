#!/bin/bash
# Boot the baseline A1200/030 rig, run HOMM2:autorun, wait for it to finish.
# Usage: emu/run.sh <autorun-script> [timeout-s] [shot-name]
#   The autorun script must end with: Echo >HOMM2:out/done "ok"
#   If shot-name is given, a screenshot is taken when HOMM2:out/shot appears (its content is the
#   delay in seconds before shooting) and stored in emu/shots/<shot-name>.png.
#   Programs can also ask for several: HOMM2:out/shot.<label> (content: delay) gives
#   emu/shots/<shot-name>-<label>.png, then HOMM2:out/taken.<label> is created.
set -u
# Never run two rigs at once: they would share build/hd. mkdir is atomic, so two callers
# cannot both get the lock; exit 2 tells the caller to try again later.
lock="$(cd "$(dirname "$0")" && pwd)/.rig.lock"
if ! mkdir "$lock" 2>/dev/null; then
  # A lock whose owner is gone is stale.
  if [ -f "$lock/pid" ] && ! kill -0 "$(cat "$lock/pid")" 2>/dev/null; then
    rm -rf "$lock"; mkdir "$lock" 2>/dev/null || { echo "run.sh: rig busy" >&2; exit 2; }
  else
    echo "run.sh: a homm2 WinUAE is already running" >&2; exit 2
  fi
fi
echo $$ >"$lock/pid"
trap 'rm -rf "$lock"' EXIT
if ps -axo command | grep -q "[.]/bin/winuae -f $(cd "$(dirname "$0")" && pwd)/"; then
  echo "run.sh: a homm2 WinUAE is already running" >&2; exit 2
fi
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
script=${1:?usage: run.sh <autorun> [timeout] [shot]}; timeout=${2:-120}; shot=${3:-}
hd=$root/build/hd; out=$hd/out
mkdir -p "$out" "$here/shots" "$here/out"; rm -rf "$out"/*
cp "$script" "$hd/autorun"
export UAE_SCREENSHOT_DIR=$here/out
rm -f "$here/out/shot.req" "$here/out/shot.done"
(cd "$here" && exec ./bin/winuae -f "$here/${UAE_CONFIG:-a1200-030.uae}" -s use_gui=no) >"$here/out/winuae.log" 2>&1 &
pid=$!
t0=$(date +%s); shot_done=0
while kill -0 $pid 2>/dev/null; do
  if [ -n "$shot" ] && [ $shot_done = 0 ] && [ -e "$out/shot" ]; then
    sleep "$(tr -dc 0-9. <"$out/shot")"
    if p=$("$here/shot.sh" "$here/out"); then cp "$p" "$here/shots/$shot.png"; echo "shot: emu/shots/$shot.png"; fi
    shot_done=1; touch "$out/shot-taken"
  fi
  if [ -n "$shot" ]; then
    for req in "$out"/shot.*; do
      [ -e "$req" ] || continue
      label=${req##*/shot.}; [ -e "$out/taken.$label" ] && continue
      sleep "$(tr -dc 0-9. <"$req")"
      if p=$("$here/shot.sh" "$here/out"); then cp "$p" "$here/shots/$shot-$label.png"; echo "shot: emu/shots/$shot-$label.png"; fi
      touch "$out/taken.$label"
    done
  fi
  [ -e "$out/done" ] && break
  if [ $(( $(date +%s) - t0 )) -ge "$timeout" ]; then
    echo "run.sh: timeout after ${timeout}s" >&2
    if p=$("$here/shot.sh" "$here/out"); then cp "$p" "$here/shots/timeout.png"; echo "shot: emu/shots/timeout.png"; fi
    break
  fi
  sleep 0.5
done
kill $pid 2>/dev/null
for _ in 1 2 3 4 5 6 7 8 9 10; do kill -0 $pid 2>/dev/null || break; sleep 0.5; done
kill -9 $pid 2>/dev/null; wait $pid 2>/dev/null
rm -f "$hd/autorun"
for f in "$out"/*; do [ -f "$f" ] && { echo "== ${f#$hd/}"; cat "$f"; }; done
[ -e "$out/done" ]
