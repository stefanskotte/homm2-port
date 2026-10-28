#!/bin/bash
# Stage what tools/cf-update.sh CFRTG=1 puts on the A4000's CF card for the RTG version (both from
# the user's own archives, never committed; the staging is under build/, ignored):
#   build/hd/rtg-sys/      P96 (Picasso96.adf) and the ZZ9000's P96 driver (zz9000-drivers-*.lha):
#                          Picasso96API.library, rtg.library, emulation.library, ZZ9000.card, the
#                          ZZ9000 monitor (BOARDTYPE=ZZ9000), the Zorro III Picasso96Settings,
#                          P96Prefs: for the System partition
#   build/hd/rtg-game/     the RTG install: launcher, game, HoMM2-Prefs, build/hd/data-rtg (with
#                          the AGA data's sound and music), settings.txt (log on)
# Usage: tools/cf-rtg-stage.sh [Picasso96.adf] [zz9000-drivers.lha]
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
adf=${1:-$root/Picasso96.adf}
zz=${2:-$(ls "$root"/zz9000-drivers-*.lha | tail -1)}
abs() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }
adf=$(abs "$adf"); zz=$(abs "$zz")
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
(cd "$tmp" && xdftool "$adf" read Picasso96.lha && { lha xq Picasso96.lha 2>/dev/null || true; })
(cd "$tmp" && { lha xq "$zz" 2>/dev/null || true; })
p=$tmp/Picasso96Install
z=$(ls -d "$tmp"/zz9000-drivers-*/ZZ9000Installer)

sys=$root/build/hd/rtg-sys
rm -rf "$sys"; mkdir -p "$sys/Libs/Picasso96" "$sys/Devs/Monitors" "$sys/Prefs"
cp "$p/Libs/Picasso96API.library" "$sys/Libs/"
cp "$p/Libs/Picasso96/rtg.library" "$p/Libs/Picasso96/emulation.library" "$sys/Libs/Picasso96/"
cp "$z/Libs/Picasso96/ZZ9000.card" "$sys/Libs/Picasso96/"
cp "$p/devs/monitors/Picasso96" "$sys/Devs/Monitors/ZZ9000"; chmod +x "$sys/Devs/Monitors/ZZ9000"
"$root/build/host/mkicon" -tt BOARDTYPE=ZZ9000 -tt FAKENATIVEMODES=No -tt DISPLAYCHAIN=Yes "$sys/Devs/Monitors/ZZ9000.info"
cp "$z/Devs/Picasso96Settings-Z3" "$sys/Devs/Picasso96Settings"
cp "$p/prefs/P96Prefs" "$p/prefs/P96Prefs.info" "$sys/Prefs/"; chmod +x "$sys/Prefs/P96Prefs"

make -C "$root" -s build/hd/scroll-rtg build/hd/Heroes2 build/hd/HoMM2-Prefs build/host/mkicon
g=$root/build/hd/rtg-game/HoMM2-RTG
rm -rf "$root/build/hd/rtg-game"; mkdir -p "$g"
"$root/tools/m68k-gcc" m68k-amigaos-strip -o "$g/Heroes2.game" "$root/build/hd/scroll-rtg"
cp "$root/build/hd/Heroes2" "$root/build/hd/HoMM2-Prefs" "$g/"
chmod +x "$g/Heroes2" "$g/Heroes2.game" "$g/HoMM2-Prefs"
"$root/build/host/mkicon" "$g/Heroes2.info"
"$root/build/host/mkicon" -shape box -stack 16384 "$g/HoMM2-Prefs.info"
cp -R "$root/build/hd/data-rtg" "$g/data"
rm -f "$g/data/loading.bin" # (the game makes it again at its first start)
printf 'h2conv -t rtg\n' >"$g/data/RTG"
printf '[amiga]\nlog = on\n' >"$g/settings.txt"
"$root/build/host/mkicon" -drawer -shape drawer "$root/build/hd/rtg-game/HoMM2-RTG.info"
du -sh "$sys" "$g"
