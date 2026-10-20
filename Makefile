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
GAME_SRC := $(wildcard src/game/*.c)
SCROLL_SRC := src/amiga/scroll.c src/amiga/assets.c src/conv/mp2.c src/conv/io.c src/amiga/blit.c src/amiga/display.c src/amiga/mapcomp.c \
              src/amiga/pointer.c src/amiga/ring.c src/amiga/sprpanel.c src/amiga/heroview.c \
              src/amiga/text.c src/amiga/panelinfo.c src/amiga/dialog.c src/amiga/fogdraw.c src/amiga/panellist.c $(GAME_SRC)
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

herotest: all
	emu/run.sh tests/hero-walk.autorun 600 hero

clean:
	rm -rf build/host build/hd/scroll build/hd/h2conv build/hd/copdump build/hd/disptest build/hd/data build/hd/data-spr \
	       build/hd/maps build/conv-out

.PHONY: all convert scrolltest herotest clean
