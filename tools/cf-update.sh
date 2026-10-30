#!/bin/bash
# Update the A4000's CF card (or its master image) with the current build, and fetch what the
# game wrote on the real Amiga: WinUAE boots the card itself, with the project's build/hd as
# HOMM2:. The card's S:User-startup runs HOMM2:cf-autorun when HOMM2: is there (on the real
# Amiga it is not, and nothing happens).
#
#   tools/cf-update.sh                  the master image, build/cf/HoMM2-A4000-CF.img
#   tools/cf-update.sh /dev/disk4       the card in a card reader (diskutil list shows it;
#                                       first: sudo chown $USER /dev/disk4 /dev/rdisk4)
#   CFGAME=0 tools/cf-update.sh ...     only fetch, don't copy the game
#   CFRTG=1 tools/cf-update.sh ...      also install the RTG version (docs/rtg.md), once: P96 and the
#                                       ZZ9000's driver on System:, Heroes2-RTG.game and data-rtg in
#                                       Games:HoMM2 (staged by tools/cf-rtg-stage.sh from the user's
#                                       own archives)
#
# A card with the RTG version in a drawer of its own (Games:HoMM2-RTG, before both versions shared
# Games:HoMM2) has it moved: its data becomes Games:HoMM2/data-rtg (less the sound and music, which
# both read from data), the drawer is deleted after its log, settings and saves are fetched.
#
# Copies the launcher, the game, the converters and the ReadMe of `make release` into
# Games:HoMM2; fetches Games:HoMM2's log.txt, log-old.txt, settings.txt and saves/ into
# build/cf/from-card/<date-time>/; write-protects the partitions so WinUAE can be stopped.
# Nothing here is written anywhere but the card (or image) and build/.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
cf=$root/build/cf
dev=${1:-$cf/HoMM2-A4000-CF.img}
game=${CFGAME:-1}
rtg=${CFRTG:-0}

# The target must be the HoMM2 card: an RDB with the partitions System, Games and Work.
if [ "${dev#/dev/}" != "$dev" ]; then
  case "$dev" in /dev/disk0|/dev/disk0s*|/dev/rdisk0*) echo "cf-update: not the internal disk" >&2; exit 1;; esac
  [ -r "$dev" ] && [ -w "$dev" ] || { echo "cf-update: no access to $dev: sudo chown $USER $dev ${dev/disk/rdisk}" >&2; exit 1; }
fi
info=$("$root/tools/.venv/bin/rdbtool" "$dev" info 2>/dev/null) || { echo "cf-update: no Amiga RDB on $dev" >&2; exit 1; }
for p in DH0 DH1 DH2; do
  grep -q "$p" <<<"$info" || { echo "cf-update: $dev has no $p: not the HoMM2 card" >&2; echo "$info" >&2; exit 1; }
done

[ "$game" = 0 ] || make -C "$root" -s release >/dev/null
hd=$root/build/hd
if [ "$rtg" != 0 ]; then "$root/tools/cf-rtg-stage.sh" >/dev/null; fi
if [ "$game" != 0 ]; then rm -rf "$hd/release"; cp -R "$root/build/release" "$hd/release"; fi
out=$cf/from-card/$(date +%Y%m%d-%H%M%S)
mkdir -p "$out"

{
  echo '; written by tools/cf-update.sh'
  echo 'FailAt 1000'  # a failed copy must not stop the script before the write protection
  echo 'MakeDir HOMM2:out/card HOMM2:out/card/saves'
  if [ "$game" != 0 ]; then
    echo 'Copy HOMM2:release/HoMM2-Install/files/Heroes2 HOMM2:release/HoMM2-Install/files/Heroes2.game HOMM2:release/HoMM2-Install/files/Heroes2-RTG.game Games:HoMM2/ CLONE >>HOMM2:out/card/copied.txt'
    echo 'Copy HOMM2:release/HoMM2-Install/ReadMe Games:HoMM2/ CLONE >>HOMM2:out/card/copied.txt'
    echo 'Copy HOMM2:release/HoMM2-Install/files/HoMM2-Prefs HOMM2:release/HoMM2-Install/files/HoMM2-Prefs.info Games:HoMM2/ CLONE >>HOMM2:out/card/copied.txt'
    # data files whose format grew since the card was installed (made from the same game files
    # by the host converter: build/hd/data)
    echo 'Copy HOMM2:data/pointer.bin HOMM2:data/SPELLINL.obj Games:HoMM2/data/ CLONE >>HOMM2:out/card/copied.txt'
    echo 'Copy HOMM2:release/HoMM2-Install Work:HoMM2-Install ALL CLONE >>HOMM2:out/card/copied.txt'
    echo 'Copy HOMM2:release/HoMM2-Install.info Work: CLONE >>HOMM2:out/card/copied.txt'
  fi
  # the RTG version in a drawer of its own (before): its log, settings and saves fetched, its
  # graphics moved into Games:HoMM2 (a rename, nothing copied), the drawer deleted
  echo 'If EXISTS Games:HoMM2-RTG'
  echo '  MakeDir HOMM2:out/card/rtg HOMM2:out/card/rtg/saves'
  echo '  Copy Games:HoMM2-RTG/log.txt Games:HoMM2-RTG/log-old.txt Games:HoMM2-RTG/settings.txt HOMM2:out/card/rtg/ QUIET'
  echo '  Copy Games:HoMM2-RTG/saves/#? HOMM2:out/card/rtg/saves/ QUIET'
  echo '  If EXISTS Games:HoMM2-RTG/data/RTG'
  echo '    If NOT EXISTS Games:HoMM2/data-rtg'
  echo '      Rename Games:HoMM2-RTG/data Games:HoMM2/data-rtg >>HOMM2:out/card/copied.txt'
  echo '      Delete Games:HoMM2/data-rtg/sfx.bin Games:HoMM2/data-rtg/music Games:HoMM2/data-rtg/cdaudio Games:HoMM2/data-rtg/loading.bin ALL FORCE QUIET'
  echo '    EndIf'
  echo '  EndIf'
  echo '  Delete Games:HoMM2-RTG Games:HoMM2-RTG.info ALL FORCE QUIET'
  echo '  Echo "moved Games:HoMM2-RTG into Games:HoMM2" >>HOMM2:out/card/copied.txt'
  echo 'EndIf'
  if [ "$game" != 0 ]; then # (the troop info window's spell icons, 2026-10-30)
    echo 'If EXISTS Games:HoMM2/data-rtg'
    echo '  Copy HOMM2:data-rtg/SPELLINL.obj Games:HoMM2/data-rtg/ CLONE >>HOMM2:out/card/copied.txt'
    echo 'EndIf'
  fi
  if [ "$rtg" != 0 ]; then
    echo 'Copy HOMM2:rtg-sys System: ALL CLONE >>HOMM2:out/card/copied.txt'
    echo 'Copy HOMM2:rtg-game/HoMM2 Games:HoMM2 ALL CLONE >>HOMM2:out/card/copied.txt'
  fi
  echo 'Copy Games:HoMM2/log.txt Games:HoMM2/log-old.txt Games:HoMM2/settings.txt HOMM2:out/card/ QUIET'
  echo 'Copy Games:HoMM2/saves/#? HOMM2:out/card/saves/ QUIET'
  echo 'Version Games:HoMM2/Heroes2.game >HOMM2:out/card/version.txt'
  echo 'Info >HOMM2:out/card/info.txt'
  echo 'Lock Games: ON'
  echo 'Lock Work: ON'
  echo 'Lock System: ON'
  echo 'Echo >HOMM2:out/done "ok"'
} >"$hd/cf-autorun"
printf 'Echo >HOMM2:out/done "unused: the card runs HOMM2:cf-autorun"\n' >"$hd/cf-dummy.autorun"

sed "s#^hardfile2=rw,DH0:[^,]*,#hardfile2=rw,DH0:$dev,#" "$cf/boot-image-rig.uae" >"$cf/cf-update.uae"
r=2
until [ $r -ne 2 ]; do
  set +e; UAE_CONFIG=../build/cf/cf-update.uae "$root/emu/run.sh" "$hd/cf-dummy.autorun" 300 cfupd; r=$?; set -e
  [ $r -eq 2 ] && sleep 20
done
cp -R "$hd/out/card/." "$out/" 2>/dev/null || true
rm -f "$hd/cf-autorun" "$hd/cf-dummy.autorun"
[ $r -eq 0 ] || { echo "cf-update: the emulator run failed ($r); see emu/out/winuae.log" >&2; exit 1; }
echo "cf-update: $dev updated$([ "$game" = 0 ] && echo ' (fetch only)'); from the card: $out"
cat "$out/version.txt" 2>/dev/null || true
