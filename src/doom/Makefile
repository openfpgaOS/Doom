# Chocolate Doom — openfpgaOS custom core
#
# Two build paths:
#   make test   — build PC host binary (app_pc) via SDK SDL2 backend
#   make all    — build RISC-V ELF for the Analogue Pocket
#
# The openfpgaOS port replaces chocolate-doom's SDL-based I/O with SDK
# equivalents. Game core (cdoom/) is unmodified chocolate-doom. Shim
# files (shim/) provide i_video / i_input / i_sound / i_main that route
# through the SDK.
#
# Targets:
#   make              Build the custom core (ELF + build/doom/ bundle)
#   make debug        Build, push via UART, stream console
#   make copy         Copy this custom core to Pocket SD
#   make package      Package this custom core into a ZIP
#   make test         Test on desktop (SDL2)
#   make clean        Remove build artifacts
#

APP       = doom
TARGET   ?= pocket
MISTER_IP ?= mister.local
SDK_DIR   = ../sdk
ROOT      = $(realpath $(CURDIR)/../..)
OBJ_DIR   = $(ROOT)/.obj/$(APP)
BUILD_DIR = $(OBJ_DIR)
# PGO=1 (default): use the execution profile in pgo/. PGO_TRAIN=1: count every branch and print the counters at the
# end of a timedemo. See pgo/README.txt.
PGO       ?= 1
PGO_TRAIN ?= 0
ifeq ($(PGO_TRAIN),1)
OBJ_DIR   := $(ROOT)/.obj/$(APP)-train
APP_LD    := $(OBJ_DIR)/train.ld
endif
DIST      = $(ROOT)/dist/$(APP)
OUT       = $(ROOT)/build/$(TARGET)/$(APP)
RUNTIME   = $(ROOT)/runtime
GAME_ASSETS = $(wildcard *.wad *.dat)

# ── Sources ────────────────────────────────────────────────────────────
SHIM_SRCS   = $(filter-out $(if $(filter 1,$(PGO_TRAIN)),,shim/pgo_train.c),$(wildcard shim/*.c))
CDOOM_SRCS  = $(filter-out cdoom/w_file_win32.c cdoom/z_native.c,$(wildcard cdoom/*.c))
DOOM_SRCS   = $(wildcard cdoom/doom/*.c)

# Keep the hot renderer translation units together on Pocket's single-issue
# CPU. Order also controls their APP_BRAM functions/data and branch/cache
# placement. Validated with normal ELFs replaying Doom II and SIGIL inputs;
# see docs/pocket-performance.md before changing this order.
ifeq ($(TARGET),pocket)
POCKET_RENDER_SRCS = cdoom/doom/r_segs.c cdoom/doom/r_bsp.c \
                    cdoom/doom/r_plane.c cdoom/doom/r_things.c \
                    cdoom/doom/r_gpu.c cdoom/doom/r_main.c
DOOM_SRCS := $(POCKET_RENDER_SRCS) $(filter-out $(POCKET_RENDER_SRCS),$(DOOM_SRCS))
endif

SDK_MIDI    = $(SDK_DIR)/of_midi.c $(SDK_DIR)/of_smp_voice.c \
              $(SDK_DIR)/of_smp_bank.c $(SDK_DIR)/of_smp_tables.c

SRCS        = $(SHIM_SRCS) $(CDOOM_SRCS) $(DOOM_SRCS) $(SDK_MIDI)
SRCS_CXX    =

# ── Per-app CFLAGS (applied on top of sdk.mk SDK_CFLAGS) ──────────────
CFLAGS  = -Ishim -Icdoom -Icdoom/doom
CFLAGS += -DDISABLE_SDL2MIXER -DDISABLE_SDL2NET
CFLAGS += -DSMP_MAX_VOICES=20
# The compact GPU wall loop leaves room for the 1 kHz envelope tick in BRAM.
CFLAGS += -DSMP_VOICE_FAST_TICK=1
CFLAGS += -DOF_DOOM   # selects the Doom-only shim paths (e.g. i_pcmmusic.c)
CFLAGS += -Wno-unused-parameter -Wno-unused-function
CFLAGS += -Wno-unused-variable -Wno-sign-compare
CFLAGS += -Wno-missing-field-initializers -Wno-unused-but-set-variable
CFLAGS += -Wno-format-truncation -Wno-format -Wno-pointer-sign
CFLAGS += -Wno-implicit-fallthrough -Wno-unused-result
CFLAGS += -Wno-maybe-uninitialized -Wno-address
# chocolate-doom uses many old-style prototypes / pre-C99 patterns
CFLAGS += -Wno-strict-prototypes -Wno-old-style-definition
CFLAGS += -MMD -MP

# Keep hot renderer code inside APP_BRAM.  The SDK default 64-byte function
# alignment over-pads this app now that the renderer has more GPU paths.
CFLAGS += -falign-functions=16 -falign-loops=16

# Optional renderer instrumentation.  Keep counters off for release timing:
#   make PERF=1          # enable render pipeline counters
#   make TRACES=1        # pacing/fuzz/slow traces; use -pacingtrace, etc.
#   make PERFDETAIL=1    # PERF plus hot-loop BSP/plane work counters
#   make PERFTIMING=1    # PERFDETAIL plus microsecond timings; heaviest mode
PERF ?= 0
ifeq ($(PERF),1)
CFLAGS += -DR_RENDER_PERF=1
endif

ifeq ($(TRACES),1)
CFLAGS += -DR_RUNTIME_TRACES=1
endif

ifeq ($(PERFDETAIL),1)
CFLAGS += -DR_RENDER_PERF=1 -DR_RENDER_PERF_DETAIL=1
endif

ifeq ($(PERFTIMING),1)
CFLAGS += -DR_RENDER_PERF=1 -DR_RENDER_PERF_DETAIL=1 -DR_RENDER_PERF_DETAIL_TIMING=1
endif

ifeq ($(PERFTIMING),1)
# Timing probes are heavier than count-only detail; use the tightest
# alignment so the diagnostic build remains linkable.
CFLAGS += -falign-functions=4 -falign-loops=4
endif

# PCM/CD-music diagnostics: log the music WAD, track lookups, and refill
# success/fail counters to /pcmlog.txt on the (writable) boot vhd, so a
# "music loops every few seconds" report can be pinned to track-mismatch vs.
# S2 refill failure.  Off by default; enable with `make PCMLOG=1`.
PCMLOG ?= 0
ifeq ($(PCMLOG),1)
CFLAGS += -DPCM_DIAG
endif

.DEFAULT_GOAL := all

include $(SDK_DIR)/sdk.mk

# Source order affects the linked layout even when no object needs rebuilding.
$(OBJ_DIR)/app.elf: Makefile

-include $(APP_OBJS:.o=.d) $(OF_INIT_OBJ:.o=.d) $(OF_SDL2_OBJ:.o=.d)

# ── Execution profile ────────────────────────────────────────────────
# GCC mixes the name of the object file into the profile IDs of static functions, so training and use both give
# the objects the made-up name PGO_KEY + path (-dumpdir); a build does not depend on where the tree lies.
# -MF keeps the dependency files local. A function that has changed since the training is compiled without its
# profile, with a warning.
PGO_DIR := $(CURDIR)/pgo
PGO_KEY := /doom-profile/
PGO_ALL := $(APP_OBJS) $(OF_INIT_OBJ) $(OF_SDL2_OBJ)
pgo_name = -dumpdir $(PGO_KEY)$(filter-out ./,$(dir $(@:$(OBJ_DIR)/%=%))) -MF $(@:.o=.d)
ifeq ($(PGO_TRAIN),1)
$(PGO_ALL): CFLAGS += -fprofile-generate -fprofile-info-section=gcov_info -fprofile-update=single $(pgo_name)
$(call sdk_app_object,shim/pgo_train.c): CFLAGS += -fno-profile-generate -fno-profile-arcs -fno-profile-values
LDFLAGS += -Wl,--wrap=I_Error
# The counting code is too large for the on-chip region: the training build keeps OF_FASTTEXT code in SDRAM.
$(APP_LD): $(SDK_DIR)/app.ld
	@mkdir -p $(@D)
	awk '/[*][(][.]text[*][)]/ {print "*(.app_fasttext* .app_fastrodata*)"} /[*][(][.]data[*][)]/ {print "*(.app_fastdata*)"} 1' $< > $@
LIBS := -Wl,--start-group -lgcov -lc -lm -lgcc -Wl,--end-group
else ifeq ($(PGO),1)
PGO_OBJS := $(foreach o,$(PGO_ALL),$(if $(wildcard $(PGO_DIR)$(PGO_KEY)$(o:$(OBJ_DIR)/%.o=%.gcda)),$(o)))
ifneq ($(PGO_OBJS),)
$(PGO_OBJS): CFLAGS += -fprofile-use=$(PGO_DIR) $(pgo_name) -fprofile-correction -Wno-error=coverage-mismatch
$(PGO_OBJS): $(OBJ_DIR)/%.o: $(PGO_DIR)$(PGO_KEY)%.gcda
# Files with OF_FASTTEXT functions: no code growth, the on-chip region has 14 KB.
$(foreach f,r_bsp r_gpu r_main r_plane r_segs,$(call sdk_app_object,cdoom/doom/$(f).c)): CFLAGS += -fno-ipa-cp-clone \
	-fno-unroll-loops -fno-tracer --param=max-inline-insns-auto=15
endif
endif

# ── Build: ELF + release bundle ──────────────────────────────────────
all: $(OBJ_DIR)/app.elf release
	@$(SIZE) $<

ifeq ($(TARGET),mister)
release: game-dist        # MiSTer: the per-game bundle IS the release artifact
else
release: $(OBJ_DIR)/app.elf
	@$(SDK_DIR)/platforms/$(TARGET)/image.sh "$(APP)" "$(OBJ_DIR)/app.elf" "$(ROOT)" "$(DIST)" $(GAME_ASSETS)
endif

debug: all
	@$(ROOT)/scripts/debug.sh "$$(ls -d $(OUT)/Assets/*/common 2>/dev/null)/$(APP).elf"

copy: all
ifeq ($(TARGET),mister)
	@MISTER_IP="$(MISTER_IP)" $(SDK_DIR)/platforms/mister/copy.sh game "$(GAME)" "$(GAME_ELF)" "$(OBJ_DIR)/app.elf"
else
	@MISTER_IP="$(MISTER_IP)" $(SDK_DIR)/platforms/$(TARGET)/copy.sh "$(APP)" "$(OBJ_DIR)/app.elf"
endif

# Engine-only update — now identical to `make copy`: for MiSTer that pushes
# the loose games/OpenfpgaOS/<Game>/<GameElf> (the F-loaded engine), leaving
# boot.vhd (your wads) and the saves volume untouched.  Kept as an alias.
copy-app: all
	@$(MAKE) copy

# `make package` for MiSTer builds the per-game locked distribution (a
# boot.vhd shell + .mgl launchers + loose inis + setup.sh + external_files.csv,
# zipped for games/OpenfpgaOS/); every other target keeps the single-image
# path.  scripts/package.sh -> platforms/mister/package.sh auto-detects which.
#
# For MiSTer it ALSO generates the Downloader custom-database delivery artifact
# (releases/mister/doom.json.zip) via mkdb.py — a real ZIP-wrapped JSON the
# stock MiSTer Downloader syncs.  external_files.csv is folded into it here at
# build time (it is NOT a device file).  db_id must never change once published.
#
# Publishing model (edit these for the real release):
#   MISTER_DB_ID       downloader.ini [section] == db_id
#   MISTER_DB_BASE_URL where the STAGED tree is hosted; a local file at sd path
#                      <p> resolves to  $(MISTER_DB_BASE_URL)<p>  (base_files_url
#                      + path — the Downloader's own rule).  Host the game-dist
#                      tree under games/OpenfpgaOS/ at this base.
#   MISTER_DB_URL      where doom.json.zip itself is published (for the ini snippet)
MISTER_DB_ID       ?= openfpgaOS/openfpgaos-doom
# Version of THIS app's core.json — pins the DB's asset URLs to this
# release's own tag.  releases/latest/download is ONE pointer per REPO:
# with several release streams (doom/heretic/hexen) it resolves to
# whichever core released last, serving the wrong stream's assets.
MISTER_DB_VER  := $(shell python3 -c "import glob,json;print(json.load(open(sorted(glob.glob('$(DIST)/Cores/*/core.json'))[0]))['core']['metadata']['version'])" 2>/dev/null || echo 0.0.0)
MISTER_DB_BASE_URL ?= https://github.com/openfpgaOS/Doom/releases/download/doom-mister-v$(MISTER_DB_VER)/
# The DB itself is tiny — committed to the repo and served via raw, a
# stable per-game pointer immune to the shared 'latest' problem.
MISTER_DB_URL      ?= https://raw.githubusercontent.com/openfpgaOS/Doom/main/releases/mister/doom.json.zip
MISTER_DB          = $(ROOT)/releases/mister/$(APP).json.zip
MISTER_DB_INI      = $(ROOT)/releases/mister/$(APP).downloader.ini
ifeq ($(TARGET),mister)
# Wording for the user-supplied data files in the bundle's INSTALL.txt.
# The wads/ directory name is fixed by mkgame.sh/setup.sh; only the prose
# varies, and it used to be hardcoded to Doom's IWADs for every game.
package: export ASSET_LABEL    = commercial IWADs
package: export ASSET_EXAMPLES = DOOM2.WAD, PLUTONIA.WAD, TNT.WAD
package: game-dist
	@$(ROOT)/scripts/package.sh $(APP)
	@$(SDK_DIR)/platforms/mister/mkdb.py \
	    --staging "$(GAME_STAGE)" --sd-prefix "games/OpenfpgaOS" \
	    --menu-dir "_Computer/_OpenfpgaOS/_$(GAME)" \
	    --base-url "$(MISTER_DB_BASE_URL)" --url-mode flat --db-id "$(MISTER_DB_ID)" \
	    --external "$(GAME_CSV)" --db-url "$(MISTER_DB_URL)" \
	    --output "$(MISTER_DB)" --ini-out "$(MISTER_DB_INI)"
else
package: all
	@$(ROOT)/scripts/package.sh $(APP)
endif

# ── MiSTer per-game locked distribution (S0 boot shell + S1 saves + .mgl) ─
# The core (openfpgaOS.rbf + os.bin) is game-agnostic.  This game ships a pair
# of images: a READ-ONLY boot.vhd (S0 — /$(GAME)/common: bank.ofsf, wads added
# on-device; NO engine ELF) and a writable $(GAME).saves.vhd (S1 — one
# /$(GAME)/<Instance> subfolder of preallocated config/save slots per instance
# ini).  Splitting them keeps saves on a separate, Downloader-reserved volume
# so an update can replace boot.vhd without touching the player's saves.  The
# engine ELF ships as a LOOSE file ($(GAME)/$(GAME_ELF), next to boot.vhd): the
# firmware F-loads it at ioctl index 2 into ELF staging and serves it as slot 3,
# so an engine update is one loose-file swap (mkdb.py indexes it as a Downloader
# `files` entry) and boot.vhd never changes.  Also ships: a 4-line .mgl launcher
# per instance (S0 boot + S1 saves + F-load ELF index 2 + F-load ini index 1;
# ELF BEFORE ini — the ini F-load resets and triggers the app load), the loose
# per-instance inis, setup.sh (seeds the saves image + injects the user's wads)
# and external_files.csv (freeware wad list).
# `make package TARGET=mister` builds and zips this bundle.
#
# GAME_INIS  : canonical per-instance inis (each with [os] GAME/INSTANCE/ELF)
# GAME_STAGE : games/OpenfpgaOS/-rooted staging that package.sh zips
# GAME_COMMON: throwaway dir feeding mkgame the ELF + bank.ofsf (kept OUT of
#              the staging so it is never zipped)
GAME        = Doom
GAME_INIS   = $(DIST)/Assets/doom/common
GAME_STAGE  = $(ROOT)/build/mister/$(APP)
GAME_COMMON = $(ROOT)/build/mister/.$(APP)-common
GAME_ELF    = doom.elf
GAME_CSV    = $(DIST)/mister/external_files.csv
# Without an explicit size mkgame sizes from the COMMON payload alone and lands
# on the 48 MB FAT32 floor — too small for a real IWAD set (~75 MB commercial
# alone), let alone a PWAD collection — real collections run to hundreds of MB.  The shell ships as a gzipped template
# (mostly zeros), so a generous size costs almost nothing to download.
GAME_BOOT_MB = 1024

game-dist: $(OBJ_DIR)/app.elf
	@rm -rf "$(GAME_STAGE)" "$(GAME_COMMON)"
	@mkdir -p "$(GAME_STAGE)/$(GAME)/wads" "$(GAME_COMMON)"
	@cp "$(RUNTIME)/bank.ofsf" "$(GAME_COMMON)/bank.ofsf"
	@$(SDK_DIR)/platforms/mister/mkgame.sh --no-elf --saves-out "$(GAME_STAGE)/$(GAME)/$(GAME).saves.vhd" "$(GAME)" "$(GAME_INIS)" "$(GAME_COMMON)" "$(GAME_STAGE)/$(GAME)/boot.vhd" $(GAME_BOOT_MB)
	@gzip -9nf "$(GAME_STAGE)/$(GAME)"/boot*.vhd
	@$(SDK_DIR)/platforms/mister/mkmgl.sh "$(GAME)" "$(GAME_INIS)" "$(GAME_STAGE)"
	@cp "$(OBJ_DIR)/app.elf" "$(GAME_STAGE)/$(GAME)/$(GAME_ELF)"
	@cp "$(GAME_INIS)"/*.ini "$(GAME_STAGE)/$(GAME)/"
	@sed 's|^GAME_DEFAULT=.*|GAME_DEFAULT="$(GAME)"|' "$(SDK_DIR)/platforms/mister/setup.sh" > "$(GAME_STAGE)/$(GAME)/setup.sh"
	@chmod +x "$(GAME_STAGE)/$(GAME)/setup.sh"
	@cp "$(GAME_CSV)" "$(GAME_STAGE)/$(GAME)/external_files.csv"
	@rm -rf "$(GAME_COMMON)"
	@echo "  game-dist staged -> $(GAME_STAGE)"

# ── PC build (SDL2) ──────────────────────────────────────────────────
# sdk.mk's generic app_pc rule picks up $(CFLAGS) -- set above -- and
# $(SRCS), so no per-app recipe override is needed.
test: app_pc

clean: sdk-clean
	rm -f $(APP_OBJS:.o=.d) $(OF_INIT_OBJ:.o=.d) $(OF_SDL2_OBJ:.o=.d)
	rm -rf $(OUT) app_pc

.PHONY: all release debug copy package test clean game-dist
