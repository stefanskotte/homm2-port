# Heroes of Might and Magic II for the Amiga

A native Amiga version of *Heroes of Might and Magic II: The Succession Wars* (and *The Price
of Loyalty*), for AGA Amigas with a 68030.

It is made of three parts:

- **The game rules come from [fheroes2](https://github.com/ihhub/fheroes2).** The map,
  heroes, castles, kingdoms and economy, battles, the battle AI and the computer players are
  translated from fheroes2's C++ into plain C99, function by function. The C uses integer
  maths, fixed-size structures and compact data, to fit an Amiga's memory. Comments point to
  the fheroes2 source each part comes from. Host and Amiga builds are tested against each
  other.
- **The engine is new Amiga code.** None of it comes from fheroes2:
  - planar AGA graphics with hardware ring-buffer scrolling, copper lists and blitter
    compositing, with no chunky-to-planar conversion;
  - the battle, castle and hero screens, dialogs and panel;
  - Paula sound and music (Protracker modules, or the game CD's music);
  - CDXL video playback;
  - the installer and asset converter.
- **The graphics, sounds, maps, music and videos are the original game's.** The installer
  takes them from the player's own copy of the game and converts them on the Amiga. No game
  data is in this repository or in the release archive.

## Status

Version 0.1 is a test release. The full game plays:

- single scenarios, hot-seat and the campaigns;
- battles and sieges with all their spells and animations;
- towns, heroes, the kingdom overview, saving and loading;
- the videos and the high scores.

Not done yet:

- OCS/ECS and RTG graphics: the game is AGA only for now;
- MIDI and AHI music;
- network play.

## Requirements

- An AGA Amiga (A1200, A4000) with a 68030 or better. The game is tuned for a 68030 at
  25 MHz; a 68020 is untested.
- 2 MB chip RAM and 16 MB fast RAM (12 MB is too little for some screens, 8 MB too little to
  load a map).
- AmigaOS 3.2 (3.1 and 3.9 are untested).
- About 75 MB of hard disk space, plus space for the videos and the CD music if you want them.
- Your own copy of the game: the original CD, or the GOG version's files.

The display is PAL 640×480, interlaced by default. A DblPAL mode without flicker is an
option, for monitors that take 27 kHz or for a scandoubler.

## Installing

Unpack `HoMM2-<version>.lha` and double-click `Install-HoMM2`. The installer then:

1. asks where your copy of the game is;
2. converts the game's graphics and sounds for the Amiga (about an hour on a 68030/25);
3. optionally converts the videos, and copies the CD's music to the hard disk.

The archive's `ReadMe` has the details.

## Building

You need a POSIX host with Docker. The compiler is bebbo's m68k-amigaos-gcc, run from the
`amigadev/crosstools` image through `tools/m68k-gcc`. The AmigaOS 3.2 NDK goes in `NDK3.2/`.

```sh
make all        # the game, the launcher, the converters (Amiga and host builds)
make release    # build/release/HoMM2-<version>.lha: the installer archive
```

To test on WinUAE, `emu/run.sh` runs an AmigaDOS script on an emulated A1200/030. It needs
a Kickstart 3.2 ROM and an OS 3.2 system in `emu/dh0`, neither of which is part of the
repository. The Makefile's test targets (`menutest`, `battleplay`, `installtest`, ...) all use
it, and their comments say what each one checks. The tests need the original game's files in
`orig/`, which are not part of the repository either.

## Licence

GPL-2.0-or-later (see `LICENSE`), as fheroes2. Music playback uses
[ptplayer](http://aminet.net/package/mus/play/ptplayer) by Frank Wille, which is in the
public domain.

Heroes of Might and Magic is a trademark of its owners. This is not an official product, and
it needs your own copy of the game.
