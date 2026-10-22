# HoMM2 for Amiga -- build.
#   make            host converter, Amiga converter, the scroller
#   make convert    install orig/gog into build/hd (data/ as the installer would, maps/),
#                   and host reference renders of MAP into build/conv-out
#   make scrolltest boot the A1200/030 rig and run the scrolling benchmark (with screenshots)
#   make castletest the castle screen, scripted (screenshots in emu/shots/castle-*.png, castle2-*.png:
#                   a town on HEROES.MP2 that becomes a castle)
#   make launchtest the launcher (the installed Heroes2) and the startup timings
#   make menutest   the front end and the file menu, scripted: new game, a turn, save, new game,
#                   load (checked), memory before and after (screenshots in emu/shots/menu-*.png)
ROOT    := $(CURDIR)
# The toolchain's bundled NDK 3.2 headers are used: the inline/ stubs in NDK3.2R4 miscompile
# with this gcc (library offsets come out positive). NDK3.2/ stays the API reference.
NDK     := $(ROOT)/NDK3.2/NDK3.2R4/Include_H
M68K    := $(ROOT)/tools/m68k-gcc
CC68    := $(M68K) m68k-amigaos-gcc
# -fbbb without 'i': bebbo's auto-increment pass miscompiles (post-increments a base register
# that later address offsets were not adjusted for; seen in action_stay_in_front).
BBB := -fbbb=abcefhlmnprsz0
CFLAGS68 := -noixemul -m68030 -msoft-float -O2 $(BBB) -fomit-frame-pointer -Wall -Wno-pointer-sign -D__USE_NEW_TIMEVAL__
HOSTCC  := cc
HOSTCFLAGS := -std=c99 -O2 -Wall -Wextra
MAP     ?= orig/gog/MAPS/BROKENA.MP2

CONV_SRC := $(filter-out src/conv/h2sound.c src/conv/mkicon.c,$(wildcard src/conv/*.c))
# Frank Wille's ptplayer (third_party/ptplayer), assembled OS-friendly (see src/amiga/ptplayer_os.asm).
PTPLAYER_O := build/obj/ptplayer_os.o
# The game rules linked into the engine (an explicit list: work in progress stays out).
GAME_SRC := src/game/action.c src/game/acttext.c src/game/advmap.c src/game/advspell.c src/game/ai.c src/game/aibattle.c src/game/aipath.c src/game/army.c src/game/castle.c src/game/fight.c src/game/fog.c src/game/fogtile.c src/game/gameover.c \
            src/game/ground.c src/game/herodata.c src/game/heroinfo.c src/game/kingdom.c src/game/mageguild.c src/game/mapedit.c src/game/mapinfo.c src/game/monster.c src/game/objinfo.c \
            src/game/objtab.c src/game/pass.c src/game/path.c src/game/qinfo.c src/game/randobj.c src/game/randtab.c src/game/rnd.c src/game/save.c \
            src/game/battle.c src/game/battle_ai.c src/game/battle_board.c src/game/battle_path.c src/game/battle_siege.c src/game/battle_spell.c \
            src/game/battle_unit.c src/game/route.c src/game/tilestate.c src/game/townrules.c src/game/turn.c src/game/world.c
# The campaigns' rules and state (campaign.h).
GAME_SRC += src/game/campaign.c
SCROLL_SRC := src/amiga/scroll.c src/amiga/assets.c src/conv/mp2.c src/conv/io.c src/amiga/blit.c src/amiga/display.c src/amiga/mapcomp.c \
              src/amiga/pointer.c src/amiga/ring.c src/amiga/sprpanel.c src/amiga/heroview.c \
              src/amiga/text.c src/amiga/panelinfo.c src/amiga/dialog.c src/amiga/fogdraw.c src/amiga/panellist.c \
              src/amiga/battlegfx.c src/amiga/battlescreen.c src/amiga/battlespell.c src/amiga/battlebook.c src/amiga/castlescreen.c src/amiga/castleinfo.c src/conv/battledef.c \
              src/amiga/audio.c src/amiga/fscreen.c src/amiga/gamefiles.c src/amiga/menuscreen.c src/amiga/recruitdlg.c src/amiga/heroscreen.c \
              src/amiga/kingdomscreen.c src/amiga/optionscreen.c src/amiga/settings.c src/amiga/hiscore.c src/amiga/fpsmeter.c src/amiga/advscreen.c src/amiga/quickinfo.c \
              $(PTPLAYER_O) $(GAME_SRC)
SCROLL_SRC += src/amiga/video.c
# The campaign screens (campaignscreen.h).
SCROLL_SRC += src/amiga/campaignscreen.c
# The game CD's music (copied to the hard disk, or played by the drive).
SCROLL_SRC += src/amiga/cdmusic.c src/conv/cdscsi.c
AMIGA_H  := $(wildcard src/amiga/*.h) $(wildcard src/game/*.h) src/common/layout.h src/common/h2ca.h src/conv/cdscsi.h

all: build/host/h2conv build/hd/scroll build/hd/h2conv build/host/h2sound build/hd/h2sound build/hd/Heroes2

build/host/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h) src/common/layout.h
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(CONV_SRC) -lm

build/hd/scroll: $(SCROLL_SRC) $(AMIGA_H)
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(SCROLL_SRC)

# The launcher, the installed "Heroes2": the loading picture at once, then Heroes2.game (scroll).
build/hd/Heroes2: src/amiga/launch.c
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -s -o $@ $<

# Its icon (a plain shield, no game art).
build/host/mkicon: src/conv/mkicon.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $<

# Startup timings with and without the launcher (and its screenshot).
launchtest: all build/hd/Heroes2
	cp build/hd/scroll build/hd/Heroes2.game
	emu/run.sh tests/launch.autorun 300 launch

# Probes for the display hardware (see the sources).
build/hd/copdump: src/probe/copdump.c
	$(CC68) $(CFLAGS68) -o $@ $<
build/hd/disptest: src/probe/disptest.c src/amiga/display.c src/amiga/display.h
	$(CC68) $(CFLAGS68) -o $@ src/probe/disptest.c src/amiga/display.c

# Battle screen test (src/amiga/battlegfx.c).
BATTLEVIEW_SRC := src/probe/battleview.c src/amiga/battlegfx.c src/amiga/assets.c src/amiga/display.c src/amiga/text.c \
                  src/amiga/fpsmeter.c src/amiga/pointer.c src/amiga/blit.c src/conv/battledef.c src/conv/mp2.c src/conv/io.c
build/hd/battleview: $(BATTLEVIEW_SRC) $(AMIGA_H) src/conv/battledef.h
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(BATTLEVIEW_SRC)

battletest: build/hd/battleview
	emu/run.sh tests/battleview.autorun 600 battle

# Battle screen (src/amiga/battlescreen.c): whole battles, AI and scripted human, with screenshots.
BATTLEPLAY_SRC := src/probe/battleplay.c src/amiga/battlescreen.c src/amiga/battlespell.c src/amiga/battlebook.c \
                  src/amiga/battlegfx.c src/amiga/assets.c src/amiga/display.c src/amiga/fpsmeter.c \
                  src/amiga/text.c src/amiga/pointer.c src/amiga/blit.c src/amiga/dialog.c src/conv/battledef.c src/conv/mp2.c \
                  src/conv/io.c src/amiga/audio.c $(PTPLAYER_O) $(GAME_SRC)
BATTLEPLAY_SRC += src/amiga/cdmusic.c src/conv/cdscsi.c
build/hd/battleplay: $(BATTLEPLAY_SRC) $(AMIGA_H) src/conv/battledef.h
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(BATTLEPLAY_SRC)

battleplay: build/hd/battleplay
	emu/run.sh tests/battleplay.autorun 900 bplay

# The spells (book, hero dialog, the animations) and the sieges on the battle screen.
battlespells: build/hd/battleplay
	emu/run.sh tests/battlespells.autorun 2400 bspell
battlesiege: build/hd/battleplay
	emu/run.sh tests/battlesiege.autorun 900 bsiege

# Test rig helper: mouse clicks for unattended runs of the Installer and requesters.
build/hd/inclick: src/probe/inclick.c
	$(CC68) $(CFLAGS68) -o $@ $<

# The same converter for AmigaOS: this becomes the installer's conversion tool.
build/hd/h2conv: $(CONV_SRC) $(wildcard src/conv/*.h) src/common/layout.h
	@mkdir -p $(dir $@)
	$(CC68) -noixemul -m68030 -msoft-float -O2 $(BBB) -std=gnu99 -Wall -o $@ $(CONV_SRC) -lm

# Sound: the effects (sfx.bin) and the user's music pack (music/), host and AmigaOS (installer step).
SOUND_SRC := src/conv/h2sound.c src/conv/agg.c src/conv/io.c
SOUND_H   := src/conv/agg.h src/conv/io.h src/common/m82.h src/common/mus.h
# The CD's music copied to the hard disk (h2sound -c): from an image or the drive.
SOUND_SRC += src/conv/cdda.c src/conv/cdscsi.c
SOUND_H   += src/conv/cdda.h src/conv/cdscsi.h src/common/h2ca.h
MUSICPACK ?= orig/musicpack
build/host/h2sound: $(SOUND_SRC) $(SOUND_H)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(SOUND_SRC)
build/hd/h2sound: $(SOUND_SRC) $(SOUND_H)
	@mkdir -p $(dir $@)
	$(CC68) -noixemul -m68030 -msoft-float -O2 $(BBB) -std=gnu99 -Wall -o $@ $(SOUND_SRC)
$(PTPLAYER_O): src/amiga/ptplayer_os.asm third_party/ptplayer/ptplayer.asm
	@mkdir -p $(dir $@)
	$(M68K) vasmm68k_mot -quiet -Fhunk -m68000 -DOSCOMPAT=1 -DNULL_IS_CLEARED=1 -Ithird_party/ptplayer -o $@ $<

# Sound test (src/amiga/audio.c): music and effects play, measured without ears.
SOUNDTEST_SRC := src/probe/soundtest.c src/amiga/audio.c src/amiga/assets.c src/conv/mp2.c src/conv/io.c src/amiga/blit.c $(PTPLAYER_O)
SOUNDTEST_SRC += src/amiga/cdmusic.c src/conv/cdscsi.c
build/hd/soundtest: $(SOUNDTEST_SRC) $(AMIGA_H) src/common/m82.h src/common/mus.h
	@mkdir -p $(dir $@)
	$(CC68) $(CFLAGS68) -o $@ $(SOUNDTEST_SRC)

soundtest: build/hd/soundtest build/host/h2sound
	@mkdir -p build/hd/data
	build/host/h2sound $(if $(wildcard $(MUSICPACK)),-m $(MUSICPACK)) orig/gog build/hd/data
	emu/run.sh tests/sound.autorun 600

convert: build/host/h2conv build/host/h2sound
	@mkdir -p build/hd/data build/hd/data-spr build/hd/maps build/conv-out
	build/host/h2conv $(if $(wildcard $(ANIMDIR)),-anim $(ANIMDIR)) orig/gog build/hd/data
	build/host/h2conv -s orig/gog build/hd/data-spr
	rm -f build/hd/data/*.ppm build/hd/data-spr/*.ppm
	find orig/gog/MAPS \( -iname '*.mp2' -o -iname '*.mx2' \) -exec cp {} build/hd/maps/ \;
	find orig/gog/MAPS \( -iname '*.h2c' -o -iname '*.hxc' \) -exec cp {} build/hd/maps/ \;
	build/host/h2conv orig/gog build/conv-out $(MAP) >/dev/null
	build/host/h2sound $(if $(wildcard $(MUSICPACK)),-m $(MUSICPACK)) orig/gog build/hd/data

scrolltest: all convert
	emu/run.sh tests/scroll-bench.autorun 600 scroll

# The installer archive: the script, the game and the converter (no game data).
package: build/hd/scroll build/hd/Heroes2 build/host/mkicon build/hd/h2conv build/hd/h2sound install/Install-HoMM2 install/Install-Videos
	@mkdir -p build/hd/install/HoMM2-Install/files
	cp install/Install-HoMM2 build/hd/install/HoMM2-Install/
	cp install/Install-Videos build/hd/install/HoMM2-Install/
	$(M68K) m68k-amigaos-strip -o build/hd/install/HoMM2-Install/files/Heroes2.game build/hd/scroll
	chmod +x build/hd/install/HoMM2-Install/files/Heroes2.game
	cp build/hd/Heroes2 build/hd/install/HoMM2-Install/files/Heroes2
	build/host/mkicon build/hd/install/HoMM2-Install/files/Heroes2.info
	cp build/hd/h2conv build/hd/install/HoMM2-Install/files/h2conv
	cp build/hd/h2sound build/hd/install/HoMM2-Install/files/h2sound

installtest: package build/hd/inclick
	@mkdir -p build/hd/src-test/DATA build/hd/src-test/MAPS
	cp orig/gog/DATA/*.AGG build/hd/src-test/DATA/
	cp orig/gog/HEROES2.EXE build/hd/src-test/
	cp orig/gog/MAPS/BROKENA.MP2 orig/gog/MAPS/ARRAX.MX2 build/hd/src-test/MAPS/ 2>/dev/null || cp orig/gog/MAPS/BROKENA.MP2 build/hd/src-test/MAPS/
	rm -rf build/hd/dest-test build/hd/mus-test
	@mkdir -p build/hd/dest-test build/hd/mus-test
	$(if $(wildcard $(MUSICPACK)/mus),cp -R $(MUSICPACK)/mus build/hd/mus-test/)
	emu/run.sh tests/install.autorun 1800 install

herotest: all
	emu/run.sh tests/hero-walk.autorun 600 hero

# The front end and the in-game file menu (src/amiga/menuscreen.c), by script, with screenshots.
menutest: all
	emu/run.sh tests/menu.autorun 1500 menu

# The castle screen (src/amiga/castlescreen.c): build and recruit by script, with screenshots.
castletest: all
	emu/run.sh tests/castle.autorun 600 castle
	emu/run.sh tests/castle2.autorun 600 castle2

# The hero screens (src/amiga/heroscreen.c): hero screen, meeting, level-up, Arena, a dwelling's
# recruit dialog, the castle's hero portrait, by script (screenshots in emu/shots/hs-*.png).
heroscreentest: all
	emu/run.sh tests/heroscreen.autorun 900 hs

# Hot seat (fheroes2 Multi-Player -> Hot Seat): the menus, the setup with two humans swapped, the
# turn passing between them under fog, the computer players, a save loaded; twice (memory at exit
# 0 the second time). Screenshots in emu/shots/hotseat-*.png.
hotseattest: all
	emu/run.sh tests/hotseat.autorun 900 hotseat

# System Options and the Amiga settings by script (emu/shots/opt-*.png), the FPS counter: the
# scripted pan with it off and on (its cost per frame in bench.txt / bench2.txt).
optionstest: all
	emu/run.sh tests/options.autorun 600 opt
fpstest: all
	emu/run.sh tests/fps.autorun 600 fps

# The videos (src/amiga/video.c, h2conv -step video): the intro at the start, WIN.SMK and LOSE.SMK
# at the end of a game, with their figures (fps, late frames, reading speed, memory) in bench.txt
# and screenshots in emu/shots/video-*.png. ANIMDIR: the game CD's videos (ANIM drawer's parent).
ANIMDIR ?= orig/cd
videotest: all build/hd/inclick
	@mkdir -p build/hd/data
	build/host/h2conv $(if $(wildcard $(ANIMDIR)),-anim $(ANIMDIR)) -step video orig/gog build/hd/data
	@mkdir -p build/hd/vsrc/ANIM
	cp $(firstword $(wildcard $(ANIMDIR)/ANIM/WIN.SMK orig/gog/ANIM/WIN.SMK)) build/hd/vsrc/ANIM/
	emu/run.sh tests/video.autorun 1500 video

# The same intro read from a hard disk file on the emulated A1200 IDE port (emu/a1200-030-ide.uae):
# build/vid.hdf, an RDB disk with an FFS partition holding video/*.cdxl (amitools' rdbtool, xdftool).
AMITOOLS ?= tools/.venv/bin
videoidetest: all
	build/host/h2conv $(if $(wildcard $(ANIMDIR)),-anim $(ANIMDIR)) -step video orig/gog build/hd/data
	rm -f build/vid.hdf
	$(AMITOOLS)/rdbtool build/vid.hdf create size=100Mi + init + add size=100% name=VID dostype=DOS3
	$(AMITOOLS)/xdftool build/vid.hdf open part=VID + format VID ffs + makedir video
	for f in build/hd/data/video/*.cdxl; do $(AMITOOLS)/xdftool build/vid.hdf open part=VID + write $$f video/; done
	UAE_CONFIG=a1200-030-ide.uae emu/run.sh tests/video-ide.autorun 600 vide

# The game CD's music (src/amiga/cdmusic.c, h2sound -c, src/common/h2ca.h). CDIMG: a raw image of
# the CD with its audio tracks (CD01.img). cdaudio: all 42 tracks into the installed data
# (build/hd/data/cdaudio, CDAFORMAT stereo | mono | adpcm | adpcm-mono).
CDIMG ?= CD01.img
CDAFORMAT ?= stereo
CDA_TRACKS := 02 11 18 25 42
cdaudio: build/host/h2sound
	@mkdir -p build/hd/data
	build/host/h2sound -c $(CDIMG) -f $(CDAFORMAT) -n x build/hd/data

build/hd/cdatest: src/probe/cdatest.c src/amiga/audio.c src/amiga/cdmusic.c src/conv/cdscsi.c src/amiga/assets.c src/conv/mp2.c src/conv/io.c src/amiga/blit.c $(PTPLAYER_O) $(AMIGA_H)
	$(CC68) $(CFLAGS68) -o $@ $(filter %.c %.o,$^)

# The emulated A1200 with an IDE hard disk (build/cda.hdf: the test tracks in the four formats)
# and an ATAPI CD drive with CDIMG (its cue sheet: build/cd/CD01.cue; emu/a1200-030-cd.uae), the
# CD mounted as CD0: with the CDFileSystem of OS 3.2 (from OS32ADF). cdaudiotest: the copy
# streamed from the emulator's host drawer and from the IDE disk in each format (CPU, reading
# rate, gaps: bench.txt), the CD played by the drive.
OS32ADF ?= $(HOME)/Downloads/workbench-3.2-adf/Install3.2.adf
CDUAE ?= a1200-030-cd.uae
CDFASTUAE ?= a1200-030-cd-fast.uae
build/cd/CD01.cue: build/host/h2sound
	@mkdir -p build/cd
	build/host/h2sound -cue $(CDIMG) | sed 's#^FILE ".*" BINARY#FILE "$(abspath $(CDIMG))" BINARY#' >$@
build/hd/cdtest/MountList:
	@mkdir -p build/hd/cdtest
	$(AMITOOLS)/xdftool $(OS32ADF) read L/CDFileSystem build/hd/cdtest/CDFileSystem
	printf 'CD0:\n FileSystem = HOMM2:cdtest/CDFileSystem\n Device = scsi.device\n Unit = 1\n Flags = 0\n Surfaces = 1\n SectorsPerTrack = 1\n SectorSize = 2048\n Mask = 0x7ffffffe\n MaxTransfer = 0x100000\n Reserved = 0\n Interleave = 0\n LowCyl = 0\n HighCyl = 0\n Buffers = 5\n BufMemType = 0\n StackSize = 2000\n Priority = 10\n GlobVec = -1\n DosType = 0x43443031\n#\n' >$@
# A fresh IDE disk (build/cda.hdf: RDB, one FFS partition CDA:) of CDAHDF bytes.
CDAHDF ?= 120Mi
cda-hdf:
	rm -f build/cda.hdf
	$(AMITOOLS)/rdbtool build/cda.hdf create size=$(CDAHDF) + init + add size=100% name=CDA dostype=DOS3
	$(AMITOOLS)/xdftool build/cda.hdf open part=CDA + format CDA ffs
cdaudio-testdata: build/host/h2sound build/hd/cdatest build/cd/CD01.cue build/hd/cdtest/MountList cda-hdf
	rm -rf build/hd/cda
	for f in stereo mono adpcm adpcm-mono; do mkdir -p build/hd/cda/$$f; \
	  build/host/h2sound -c $(CDIMG) -f $$f -t 2-43 -n x build/hd/cda/$$f >/dev/null; \
	  (cd build/hd/cda/$$f/cdaudio && for t in *.h2a; do case " $(CDA_TRACKS) " in *" $${t%.h2a} "*) ;; *) rm $$t;; esac; done); \
	  cp build/hd/data/sfx.bin build/hd/cda/$$f/; done
	for f in stereo mono adpcm adpcm-mono; do $(AMITOOLS)/xdftool build/cda.hdf open part=CDA + makedir $$f + makedir $$f/cdaudio + write build/hd/cda/$$f/sfx.bin $$f/; \
	  for t in build/hd/cda/$$f/cdaudio/*.h2a; do $(AMITOOLS)/xdftool build/cda.hdf open part=CDA + write $$t $$f/cdaudio/; done; done
cdaudiotest: cdaudio-testdata
	UAE_CONFIG=$(CDUAE) emu/run.sh tests/cdaudio.autorun 1800 cda

# End to end: the real installer (install/Install-HoMM2, the Installer of OS 3.2) from a clean
# state, into a fresh drawer CDA:HoMM2 on a fresh IDE disk, the user's game CD (CDIMG) in the
# emulated ATAPI drive as the source (HEROES2:HEROES2, found by the installer), the music pack
# (MUSICPACK) from the host drawer: graphics, the music pack and the CD's music copied from the
# drive (CDAFORMAT), no videos (their default). Then install/Install-Videos adds the game's
# videos, resumes after an interrupted one, adds the campaigns' (tests/runvideos.script), and the
# installed game is started from that drawer: the intro, the main menu, twice (memory at exit). Times and sizes in bench.txt, screenshots in
# emu/shots/inst-*.png. The emulated CPU runs as fast as it can there (emu/a1200-030-cd-fast.uae):
# the real 68030/25 takes hours. installtimetest: samples of the steps at the real speed
# (emu/a1200-030-cd.uae: the palette, one video, the sound, three of the CD's tracks) to
# extrapolate the installation's time from.
CDAFMTNO = $(if $(filter mono,$(CDAFORMAT)),1,$(if $(filter adpcm,$(CDAFORMAT)),2,$(if $(filter adpcm-mono,$(CDAFORMAT)),3,0)))
installcdtest: package build/hd/inclick build/cd/CD01.cue build/hd/cdtest/MountList
	$(MAKE) cda-hdf CDAHDF=800Mi
	rm -rf build/hd/mus-test
	@mkdir -p build/hd/mus-test
	$(if $(wildcard $(MUSICPACK)/mus),cp -R $(MUSICPACK)/mus build/hd/mus-test/)
	sed 's/@CDAFMT@/$(CDAFMTNO)/' tests/installcd.autorun >build/hd/installcd.autorun
	cp tests/runvideos.script build/hd/tests-runvideos
	UAE_CONFIG=$(CDFASTUAE) emu/run.sh build/hd/installcd.autorun 7200 inst

installtimetest: package build/cd/CD01.cue build/hd/cdtest/MountList
	$(MAKE) cda-hdf CDAHDF=120Mi
	rm -rf build/hd/mus-test
	@mkdir -p build/hd/mus-test
	$(if $(wildcard $(MUSICPACK)/mus),cp -R $(MUSICPACK)/mus build/hd/mus-test/)
	UAE_CONFIG=$(CDUAE) emu/run.sh tests/installtime.autorun 3600 itime

# The adventure map's spells, world view, puzzle, digging and boats by script on Alteris
# (ADVTEST=SPELLS, BOATS; screenshots in emu/shots/adv-s-*.png, adv-b-*.png), then the view world
# on a small and an extra large map (emu/shots/advw-*.png).
advtest: all
	emu/run.sh tests/advmap.autorun 1200 adv
	emu/run.sh tests/advworld.autorun 600 advw

# The right-click information on the map, the panel's lists, the radar and the buttons by script
# (ADVTEST=QINFO on BROKENA and Alteris; screenshots in emu/shots/qi-q-*.png, qi-alt-q-*.png).
qinfotest: all
	emu/run.sh tests/qinfo.autorun 900 qi

# The battle options dialog (O) in a human battle (emu/shots/bo-options-*.png).
battleopts: build/hd/battleplay
	emu/run.sh tests/battleopts.autorun 600 bo

clean:
	rm -rf build/host build/hd/scroll build/hd/Heroes2 build/hd/Heroes2.game build/hd/h2conv build/hd/copdump build/hd/disptest build/hd/battleview build/hd/battleplay build/hd/data build/hd/data-spr \
	       build/hd/maps build/conv-out build/host/h2sound build/hd/h2sound build/hd/soundtest build/obj

PHONY_CDA := cdaudio cdaudio-testdata cdaudiotest cda-hdf installcdtest installtimetest
# The campaigns (src/game/campaign.c, src/amiga/campaignscreen.c): New Game, Campaign, the
# original campaign, the lords' choice video, the first scenario's screen (bonus, difficulty),
# the scenario won by script, the next scenario's screen, its "_Complete" save loaded, twice
# (memory at exit). Screenshots in emu/shots/camp-*.png. CAMPVIDEOS: the videos it converts.
CAMPVIDEOS ?= CHOOSEW GOOD01V GOOD02W MIXPOL8
campaigntest: all build/host/campaigntest
	build/host/campaigntest orig/gog/MAPS
	@mkdir -p build/hd/data/video build/hd/maps
	find orig/gog/MAPS \( -iname '*.h2c' -o -iname '*.hxc' \) -exec cp {} build/hd/maps/ \;
	for v in $(CAMPVIDEOS); do build/host/h2conv $(if $(wildcard $(ANIMDIR)),-anim $(ANIMDIR)) -step video:$$v orig/gog build/hd/data || exit 1; done
	emu/run.sh tests/campaign.autorun 1500 camp
build/host/campaigntest: src/game/tools/campaigntest.c $(wildcard src/game/*.c) $(wildcard src/game/*.h) src/conv/mp2.c src/conv/io.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ src/game/tools/campaigntest.c $(wildcard src/game/*.c) src/conv/mp2.c src/conv/io.c
.PHONY: campaigntest

.PHONY: $(PHONY_CDA) qinfotest advtest hotseattest optionstest fpstest battleopts heroscreentest battletest battleplay battlespells battlesiege soundtest all convert scrolltest herotest castletest menutest launchtest package installtest clean
