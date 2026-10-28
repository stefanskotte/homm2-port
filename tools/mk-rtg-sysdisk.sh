#!/bin/bash
# Build emu/dh0-rtg, the RTG test rig's system disk: a copy of emu/dh0 with P96 (the user's own
# Picasso96 3.x ADF; never committed) for WinUAE's built-in uaegfx card (emu/a1200-040-rtg.uae).
# Usage: tools/mk-rtg-sysdisk.sh <Picasso96.adf>
set -eu
adf=$(cd "$(dirname "${1:?usage: mk-rtg-sysdisk.sh <Picasso96.adf>}")" && pwd)/$(basename "$1")
root=$(cd "$(dirname "$0")/.." && pwd); dst=$root/emu/dh0-rtg
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
# (lha fails on a catalog directory's name; the files used here come out)
(cd "$tmp" && xdftool "$adf" read Picasso96.lha && { lha xq Picasso96.lha 2>/dev/null || true; })
p=$tmp/Picasso96Install
rm -rf "$dst"; cp -R "$root/emu/dh0" "$dst"
mkdir -p "$dst/Libs/Picasso96"
cp "$p/Libs/Picasso96API.library" "$dst/Libs/"
cp "$p/Libs/Picasso96/rtg.library" "$p/Libs/Picasso96/emulation.library" "$dst/Libs/Picasso96/"
# the monitor driver, named after the board (BoardType tool type); executable for the UAE filesystem
cp "$p/devs/monitors/Picasso96" "$dst/Devs/Monitors/uaegfx"; chmod +x "$dst/Devs/Monitors/uaegfx"
cp "$p/devs/Picasso96Settings.64" "$dst/Devs/Picasso96Settings"
"$root/build/host/mkicon" -tt BoardType=uaegfx -tt SettingsFile=SYS:Devs/Picasso96Settings -tt IgnoreMask=Yes \
  "$dst/Devs/Monitors/uaegfx.info"
perl -0pi -e 's/IF EXISTS HOMM2:autorun/DEVS:Monitors\/uaegfx\nIF EXISTS HOMM2:autorun/' "$dst/S/Startup-Sequence"
echo "built $dst"
