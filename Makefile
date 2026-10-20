# HoMM2 for Amiga -- build.
#   make            host converter, Amiga converter, the scroller
#   make convert    install orig/gog into build/hd (data/ as the installer would, maps/),
#                   and host reference renders of MAP into build/conv-out
#   make scrolltest boot the A1200/030 rig and run the scrolling benchmark (with screenshots)
ROOT    := $(CURDIR)
# The toolchain's bundled NDK 3.2 headers are used: the inline/ stubs in NDK3.2R4 miscompile
# with this gcc (library offsets come out positive). NDK3.2/ stays the API reference.
NDK     := $(ROOT)/NDK3.2/NDK3.2R4/Include_H
M68K    := $(ROOT)/tools/m68k-gcc
CC68    := $(M68K) m68k-amigaos-gcc
CFLAGS68 := -noixemul -m68030 -msoft-float -O2 -fomit-frame-pointer -Wall -Wno-pointer-sign -D__USE_NEW_TIMEVAL__
HOSTCC  := cc
HOSTCFLAGS := -std=c99 -O2 -Wall -Wextra
MAP     ?= orig/gog/MAPS/BROKENA.MP2

CONV_SRC := $(wildcard src/conv/*.c)
# The game rules linked into the engine (an explicit list: work in progress stays out).
GAME_SRC := src/game/action.c src/game/acttext.c src/game/ai.c src/game/aibattle.c src/game/aipath.c src/game/army.c src/game/castle.c src/game/fight.c src/game/fog.c src/game/fogtile.c \
            src/game/ground.c src/game/herodata.c src/game/kingdom.c src/game/mapedit.c src/game/monster.c src/game/objinfo.c \
            src/game/objtab.c src/game/pass.c src/game/path.c src/game/randobj.c src/game/randtab.c src/game/rnd.c \
            src/game/battle.c src/game/battle_ai.c src/game/battle_board.c src/game/battle_path.c src/game/battle_spell.c \
            src/game/battle_unit.c src/game/route.c src/game/tilestate.c src/game/turn.c src/game/world.c
SCROLL_SRC := src/amiga/scroll.c src/amiga/assets.c src/conv/mp2.c src/conv/io.c src/amiga/blit.c src/amiga/display.c src/amiga/mapcomp.c \
              src/amiga/pointer.c src/amiga/ring.c src/amiga/sprpanel.c src/amiga/heroview.c \
              src/amiga/text.c src/amiga/panelinfo.c src/amiga/dialog.c src/amiga/fogdraw.c src/amiga/panellist.c \
              src/amiga/battlegfx.c src/amiga/battlescreen.c src/conv/battledef.c $(GAME_SRC)
AMIGA_H  := $(wildcard src/amiga/*.h) $(wildcard src/game/*.h) src/common/layout.h

all: build/host/h2conv build/hd/scroll build/hd/h2conv

build/host/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h) src/common/layout.h
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(CONV_SRC) -lm

build/hd/scroll: $(SCROLL_SRC) $(AMIGA_H)
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(SCROLL_SRC)

# Probes for the display hardware (see the sources).
build/hd/copdump: src/probe/copdump.c
	$(CC68) $(CFLAGS68) -o $@ $<
build/hd/disptest: src/probe/disptest.c src/amiga/display.c src/amiga/display.h
	$(CC68) $(CFLAGS68) -o $@ src/probe/disptest.c src/amiga/display.c

# Battle screen test (src/amiga/battlegfx.c).
BATTLEVIEW_SRC := src/probe/battleview.c src/amiga/battlegfx.c src/amiga/assets.c src/amiga/display.c src/amiga/text.c \
                  src/amiga/pointer.c src/amiga/blit.c src/conv/battledef.c src/conv/mp2.c src/conv/io.c
build/hd/battleview: $(BATTLEVIEW_SRC) $(AMIGA_H) src/conv/battledef.h
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(BATTLEVIEW_SRC)

battletest: build/hd/battleview
	emu/run.sh tests/battleview.autorun 600 battle

# Battle screen (src/amiga/battlescreen.c): whole battles, AI and scripted human, with screenshots.
BATTLEPLAY_SRC := src/probe/battleplay.c src/amiga/battlescreen.c src/amiga/battlegfx.c src/amiga/assets.c src/amiga/display.c \
                  src/amiga/text.c src/amiga/pointer.c src/amiga/blit.c src/amiga/dialog.c src/conv/battledef.c src/conv/mp2.c \
                  src/conv/io.c $(GAME_SRC)
build/hd/battleplay: $(BATTLEPLAY_SRC) $(AMIGA_H) src/conv/battledef.h
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(BATTLEPLAY_SRC)

battleplay: build/hd/battleplay
	emu/run.sh tests/battleplay.autorun 900 bplay

# Test rig helper: mouse clicks for unattended runs of the Installer and requesters.
build/hd/inclick: src/probe/inclick.c
	$(CC68) $(CFLAGS68) -o $@ $<

# The same converter for AmigaOS: this becomes the installer's conversion tool.
build/hd/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h) src/common/layout.h
	@mkdir -p $(dir $@)
	$(CC68) -noixemul -m68030 -msoft-float -O2 -std=gnu99 -Wall -o $@ $(CONV_SRC) -lm

convert: build/host/h2conv
	@mkdir -p build/hd/data build/hd/data-spr build/hd/maps build/conv-out
	build/host/h2conv orig/gog build/hd/data
	build/host/h2conv -s orig/gog build/hd/data-spr
	rm -f build/hd/data/*.ppm build/hd/data-spr/*.ppm
	cp orig/gog/MAPS/*.MP2 build/hd/maps/
	build/host/h2conv orig/gog build/conv-out $(MAP) >/dev/null

scrolltest: all convert
	emu/run.sh tests/scroll-bench.autorun 600 scroll

# The installer archive: the script, the game and the converter (no game data).
package: build/hd/scroll build/hd/h2conv install/Install-HoMM2
	@mkdir -p build/hd/install/HoMM2-Install/files
	cp install/Install-HoMM2 build/hd/install/HoMM2-Install/
	cp build/hd/scroll build/hd/install/HoMM2-Install/files/Heroes2
	cp build/hd/h2conv build/hd/install/HoMM2-Install/files/h2conv

installtest: package build/hd/inclick
	@mkdir -p build/hd/src-test/DATA build/hd/src-test/MAPS
	cp orig/gog/DATA/*.AGG build/hd/src-test/DATA/
	cp orig/gog/HEROES2.EXE build/hd/src-test/
	cp orig/gog/MAPS/BROKENA.MP2 orig/gog/MAPS/ARRAX.MX2 build/hd/src-test/MAPS/ 2>/dev/null || cp orig/gog/MAPS/BROKENA.MP2 build/hd/src-test/MAPS/
	rm -rf build/hd/dest-test
	@mkdir -p build/hd/dest-test
	emu/run.sh tests/install.autorun 1800 install

herotest: all
	emu/run.sh tests/hero-walk.autorun 600 hero

clean:
	rm -rf build/host build/hd/scroll build/hd/h2conv build/hd/copdump build/hd/disptest build/hd/battleview build/hd/battleplay build/hd/data build/hd/data-spr \
	       build/hd/maps build/conv-out

.PHONY: battletest battleplay all convert scrolltest herotest package installtest clean
