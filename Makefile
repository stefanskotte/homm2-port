# HoMM2 for Amiga -- proof of concept build.
#   make            host converter + Amiga POC
#   make convert    run the converter on orig/gog for MAP into build/hd/poc
#   make test       boot the A1200/030 rig and run the full-redraw benchmark
#   make scrolltest boot the rig and run the scrolling benchmark (with screenshots)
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
POC_SRC  := src/amiga/poc.c src/amiga/assets.c src/amiga/blit.c
SCROLL_SRC := src/amiga/scroll.c src/amiga/assets.c src/amiga/blit.c src/amiga/display.c src/amiga/mapcomp.c \
              src/amiga/pointer.c src/amiga/ring.c src/amiga/sprpanel.c
AMIGA_H  := $(wildcard src/amiga/*.h) src/common/layout.h

all: build/host/h2conv build/hd/poc build/hd/scroll build/hd/h2conv

build/host/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h) src/common/layout.h
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(CONV_SRC) -lm

build/hd/poc: $(POC_SRC) $(AMIGA_H)
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(POC_SRC)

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
	@mkdir -p build/hd/poc-data build/hd/poc-spr
	build/host/h2conv orig/gog build/hd/poc-data $(MAP)
	build/host/h2conv -s orig/gog build/hd/poc-spr $(MAP)
	rm -f build/hd/poc-data/*.ppm build/hd/poc-spr/*.ppm

test: all convert
	emu/run.sh tests/poc-bench.autorun 600 poc

scrolltest: all convert
	emu/run.sh tests/scroll-bench.autorun 600 scroll

clean:
	rm -rf build/host build/hd/poc build/hd/scroll build/hd/h2conv build/hd/copdump build/hd/disptest build/hd/poc-data build/hd/poc-spr

.PHONY: all convert test scrolltest clean
