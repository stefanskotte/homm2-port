# Display targets: AGA, OCS/ECS, RTG

The installer should be able to build the game for one of three display targets, chosen by
a radio button. The default comes from detecting the machine, but the user can pick any
target, for example AGA on a machine that also has an RTG card.

## Detection and installer flow

- **Chipset:** Installer's `(database "chiprev")` reports "AA" (AGA), "ECS" or "OCS".
- **RTG:** check for `LIBS:Picasso96API.library` or `LIBS:cybergraphics.library`, and
  that the display database holds an RTG mode of at least 640x480x8.
- **Default:** RTG if found, otherwise AGA on an AA chipset, otherwise OCS/ECS.
- **Novice level:** installs the detected default without asking.
- **Average and expert levels:** show `askchoice` with the three targets, the detected one
  preselected and unavailable ones marked "(not detected)".
- **Conversion:** the choice is passed to the converter (`h2conv -t aga|ocs|rtg`), and the
  matching engine executable is copied. The game logic is shared; only the display
  back end differs.

## AGA (current)

| Aspect | Detail |
|---|---|
| Display | 640x480 interlaced, 8 bitplanes |
| Colours | 128 colours plus 128 shadow copies (shadow = bit 7), 8 entries kept for sprites |
| Scrolling | Hardware scrolling over a ring buffer |
| Measured cost | 1.6 ms per frame for scrolling, about 3 ms per animation tick on a 68030 at 25 MHz |

## OCS/ECS: viable, but a clearly reduced version

Mockup: `build/mockup/targets/compare.png`, made locally from the user's own data.

**Display options:**
- **Hires interlaced 640x480, 4 planes, 16 colours.**
  - This keeps the layout and the resolution, so text stays readable.
  - Colour is the problem. Even with a palette picked per view (an optimistic test), castles
    turn grey-blue, water goes flat, and there is no colour left for shadows.
  - One global palette for all terrains would look worse. The copper can switch palettes
    between the map band and the panel, but not within the map.
- **Lowres extra-halfbrite (EHB) at 320x240, 32 colours plus 32 half-bright.**
  - Half-bright gives shadows exactly the way the AGA version does them (one extra
    plane).
  - But all the art has to be scaled down by 2, and that blurs text and small objects.
  - Refinement (suggested by a demo coder): run it as **lowres interlaced 320x480** rather
    than 320x240. Lowres-laced pixels are twice as wide as hires-laced ones, so art halved
    horizontally only keeps the original proportions and the full 640x480 layout; only the
    horizontal detail is lost. The text then needs a redrawn narrow font.
  - EHB is the same shadow scheme as the AGA build (the top plane halves the colour), only
    with 32 base colours instead of 128, so the converter and renderer share the logic.
  - Six lowres planes leave the CPU more chip-bus slots than four hires planes.
- **Hybrid:** the copper can switch BPLCON0 at the split line, so the map band can be
  lowres EHB (colour) and the panel hires with 16 colours (readable text, palette per band).
  Dialogs drawn over the map would still be lowres.
- **Hires with 32 colours** would look good, but OCS/ECS cannot show 5 planes in hires.

**Bandwidth and CPU:**
- Hires with 4 planes takes every bitplane DMA slot during the display, so a 68000 without
  fast RAM is starved of chip-bus time.
- The game logic (AI turns, pathfinding, battles) needs a 68020 or better with fast RAM,
  whatever the chipset. A plain A500 at 7 MHz would be too slow to play.

**Memory:**
- Hires with 4 planes halves the graphics banks to about 2.3 MB, which still needs fast RAM.
- Chip RAM needs at least 1 MB: the ring buffer (190 KB), panel, sprites and sound.

**Engine work:**
- The ring scroller carries over. OCS fetches in 16 px steps, which is simpler than
  FMODE 3.
- The converter needs a plane-count/palette parameter and dithering.
- The renderer needs a 4-plane path and a shadow strategy: dithered shadows, or none.

**Verdict:** possible as an "OCS/ECS (reduced colours)" target for accelerated A500, A600
and A3000 machines. Do it after the AGA version is complete. Until then, keep the
converter and renderer parameterised by plane count.

## RTG: very viable, and the closest to the original

**Display and art:**
- 8-bit chunky screens (P96 is standard on 3.2) take the original art unchanged: the exact
  256-colour palette, the real shadow remap table, and palette-based colour cycling.
- The converter mostly copies the art; it could even read HEROES2.AGG directly.

**Rendering:**
- There is no copper hardware scrolling. Instead:
  - scroll a larger virtual screen with `ScrollVPort` where the card supports it; or
  - move the screen contents with the card's blitter (BltBitMapRastPort inside VRAM) and
    draw only the newly revealed strip.

  Either way the strip composer is the same, only chunky.
- The pointer is the Intuition pointer.
- Bonus: larger screen modes such as 800x600 or 1024x768 can show more of the map, as
  fheroes2 does.

**CPU and engine:**
- RTG machines are usually faster (040, 060, PiStorm), so a chunky renderer has room to
  spare.
- The engine needs a second display back end (screen, palette, strip blit, pointer,
  panel) behind the same interface as display.c and ring.c.

**Verdict:** worth doing as the second target, after AGA. Keep the game logic display
independent so that both back ends link the same code.

## Consequences for the code now

- **Game logic in src/game/:** plain C, with no Amiga display calls. It builds on the host
  too, which also allows fast host tests of the rules.
- **Display back ends:** the adventure map, panel and pointer code sits behind a small
  back-end interface. Today that is the AGA back end (display.c, ring.c, mapcomp.c,
  pointer.c).
- **Converter:** keeps a target switch, so that new outputs can be added without changing
  the bank format version for AGA.
