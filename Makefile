# HoMM2 for Amiga -- proof of concept build.
#   make            host converter + Amiga POC
#   make convert    run the converter on orig/gog for MAP into build/hd/poc
#   make test       boot the A1200/030 rig and run the benchmark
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
POC_SRC  := src/amiga/poc.c src/amiga/blit.c

all: build/host/h2conv build/hd/poc build/hd/h2conv

build/host/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(CONV_SRC) -lm

build/hd/poc: $(POC_SRC) src/amiga/blit.h
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(POC_SRC)

# The same converter for AmigaOS: this becomes the installer's conversion tool.
build/hd/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h)
	@mkdir -p $(dir $@)
	$(CC68) -noixemul -m68030 -msoft-float -O2 -std=gnu99 -Wall -o $@ $(CONV_SRC) -lm

convert: build/host/h2conv
	@mkdir -p build/hd/poc-data
	build/host/h2conv orig/gog build/hd/poc-data $(MAP)
	rm -f build/hd/poc-data/*.ppm

test: all convert
	emu/run.sh tests/poc-bench.autorun 600 poc

clean:
	rm -rf build/host build/hd/poc build/hd/h2conv build/hd/poc-data

.PHONY: all convert test clean
