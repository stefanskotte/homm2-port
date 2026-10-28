# The RTG target

An 8-bit chunky build of the game for graphics cards (P96, or PrismRTG through the same
graphics.library calls), next to the AGA build. Decided 2026-10-28: native chunky drawing on
the original art, developed on an 040/25 with a Zorro III card (WinUAE's uaegfx), tuned for an
030/25 at the end.

## What stays, what changes

- **Game logic (src/game) and the screens' logic:** shared. The RTG build is the same sources
  compiled with `-DH2_RTG`; the drawing code that knows bitplanes has a chunky branch.
- **Art:** the original pixels, the original 256-colour palette (KB.PAL) and the original
  shadow (darkening) table from HEROES2.EXE. No colour reduction.
- **Install:** `h2conv -t rtg` writes the same files as for AGA (banks, tables, maps' scene
  data) but with chunky pixels and no quantisation: seconds instead of the 27 minutes the
  palette step takes on an 030. The bank and table layouts stay, so the engine's asset
  handling (banks loaded on demand, sprite ids, packing) is one code path.
- **Display:** an Intuition screen on the card's 640x480x8 mode. The game composes in fast
  RAM and writes the changed rectangles with `WriteChunkyPixels`; the adventure map scrolls
  with the card's blitter (`ScrollRaster`/`BltBitMap` inside the card's memory) and draws only
  the strip that comes into view. The mouse pointer is drawn by the game (full colour).
- **Colour cycling:** palette entries changed with `LoadRGB32`, as on AGA.

## The screen mode

HoMM2-Prefs, in the game's drawer, chooses it with the system's screen mode requester: the
card's modes with 256 colours and at least 640 x 480, as its driver names them (the user's own
modes too). It goes to settings.txt (`[amiga] rtg_mode = 0x50031000`, or `auto`); the game and
the launcher take it at their next start (src/amiga/rtgmode.h: HOMM2RTGMODE first, then the
setting, then the smallest such mode). A bigger mode shows the game's 640 x 480 in its middle.
On an AGA install HoMM2-Prefs offers PAL interlaced and DblPAL (`screen`).

## Both versions in one drawer

The installer's "Both AGA and RTG" puts the two into the one HoMM2 drawer: Heroes2.game with its
graphics in data (the AGA version), Heroes2-RTG.game with its graphics in data-rtg (data-rtg/RTG
marks them); the sound and music (data/sfx.bin, data/music, data/cdaudio), the maps, the saves
and settings.txt are shared. The launcher (Heroes2) starts the RTG version when it is there and
the machine has a card mode for it, unless settings.txt says `display = aga`; HoMM2-Prefs lists
the modes of both and writes `display` with the mode picked (`aga` with `screen`, `rtg` with
`rtg_mode`; AUTO back to `auto`). Install-Videos converts the videos for each version there. An
RTG-only install keeps the same layout (its sound and music in data); one of before (the RTG game
as Heroes2.game, its graphics in data, data/RTG) still runs.

## Measured (rtgprobe, WinUAE 040, uaegfx on Zorro III)

| Operation | Time |
|---|---|
| WriteChunkyPixels, 640x480 | 5-11 ms |
| WriteChunkyPixels, 128x64 | 0.4 ms |
| ScrollRaster, whole screen | 0.1 ms |

## Chunky sprite format (RTG banks)

A sprite's `img` offset points to a run stream per row, drawn straight from the bank:

```
per row:  { u8 skip, u8 n, then n pixel bytes }...  ending with u8 0xFF
          skip 0xFE, then n: n shadow pixels (darkened through the shadow table)
```

`mask` holds the runs' length in bytes, `shadow` is `NO_DATA`. Mirrored drawing walks each run
backwards.

## Order of work

1. Rig: P96 on emu/dh0-rtg (`tools/mk-rtg-sysdisk.sh`), `emu/a1200-040-rtg.uae`, rtgprobe. Done.
2. Converter `-t rtg`; the RTG display; the full-screen layer (fscreen), text, dialogs,
   pointer: the main menu on RTG. Done (`make convert-rtg build/hd/scroll-rtg`,
   tests/rtg-start.autorun on emu/a1200-040-rtg.uae).
3. Adventure map: composer, card-blitter scrolling, panel, radar, movers, fog. Done: the ring
   is chunky in fast RAM and notes what changes (ring_dirty); each frame the card scrolls the map
   band by the view's move and gets the strips that came into view and the changed rectangles
   (tests/rtg-scroll.autorun, rtg-hero-walk.autorun, rtg-menu.autorun). Not yet: the mover-free
   layers (mapcomp.c compose_layered; tiles near movers are composed the long way).
4. Hero, castle, kingdom and the other full screens. Done: the castle screen's own engine writes
   its composed rectangles to the card; the hero screen, kingdom overview, options, recruiting,
   view world and puzzle, credits, campaign screens and high scores have chunky branches where
   they touched bitplanes (fs_at() for a pixel's place). Tests: rtg-castle, rtg-heroscreen,
   rtg-kingdom, rtg-options, rtg-credits, rtg-advmap, rtg-qinfo, rtg-campaign, rtg-gameover.
   The campaign choice waits for the RTG videos (step 6).
5. Battle. Done: the renderer composes as on AGA and writes the changed rectangles; the units are
   the run sprites (mirrored when drawn), the shaded hexes are transform runs made at the start,
   the contour, the rainbow and the hexes are encoded to runs while the game runs (ck_encode),
   the unit effects (tint, fade, stone, ripple) draw through ck_sprite_fx, the palette effects
   and cycling go to the card's palette, Armageddon's shake writes the whole picture moved.
   build/hd/battleplay-rtg runs the battle tests (rtg-battleplay, rtg-battlespells,
   rtg-battlesiege); the AGA-only code is marked AGA_ONLY (assets.h).
6. Videos: done, chunky CDXL (h2conv -t rtg writes the picture in the planes' place, the same
   size, CDXL_INFO_CHUNKY in the info byte); the player loads each frame's palette and writes the
   frame doubled to 640 x 480 (tests/rtg-video.autorun: 15 fps, nothing late). The launcher shows
   an RTG install's loading picture ("H2LC", chunky) on the card's screen.
7. The installer: done. RTG is offered (and detected: Picasso96API or cybergraphics in LIBS:),
   the RTG game (files/Heroes2-RTG.game, `make package`) is installed as Heroes2-RTG.game, the
   converter runs with -t rtg into data-rtg (marked data-rtg/RTG); "Both" installs AGA and RTG
   into the one drawer (above); the PAL/DblPAL question only for AGA (tests/rtg-install.autorun,
   tests/rtg-install-both.autorun: installed and started through the launcher).
8. HoMM2-Prefs: done (the screen mode above).
9. Still to do: using a bigger screen for more of the map, the mover-free layers, timings at real
   speed (040/25, then 030/25) and tuning.
