# Chocolate Heretic — openfpgaOS custom core
#
# Standalone Heretic core built from the same engine and FPGA shim as the
# Doom core: heretic/ holds the chocolate-doom Heretic game module, while
# cdoom/ and shim/ are symlinks into ../doom (shared engine and shim).
# -DOF_HERETIC specialises the shim's controls for Heretic.
#
# Two build paths:
#   make test   — build PC host binary (app_pc) via SDK SDL2 backend
#   make all    — build RISC-V ELF for the Analogue Pocket
#
# Targets:
#   make              Build the custom core (ELF + build/heretic/ bundle)
#   make debug        Build, push via UART, stream console
#   make copy         Copy this custom core to Pocket SD
#   make package      Package this custom core into a ZIP
#   make test         Test on desktop (SDL2)
#   make clean        Remove build artifacts
#

APP       = heretic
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
# cdoom/ and shim/ resolve through the symlinks into ../doom, so objects
# land under .obj/heretic/ and never collide with the Doom core's objects.
SHIM_SRCS    = $(filter-out $(if $(filter 1,$(PGO_TRAIN)),,shim/pgo_train.c),$(wildcard shim/*.c))
CDOOM_SRCS   = $(filter-out cdoom/w_file_win32.c cdoom/z_native.c,$(wildcard cdoom/*.c))
HERETIC_SRCS = $(wildcard heretic/*.c)

SDK_MIDI    = $(SDK_DIR)/of_midi.c $(SDK_DIR)/of_smp_voice.c \
              $(SDK_DIR)/of_smp_bank.c $(SDK_DIR)/of_smp_tables.c

SRCS        = $(SHIM_SRCS) $(CDOOM_SRCS) $(HERETIC_SRCS) $(SDK_MIDI)
SRCS_CXX    =

# ── Per-app CFLAGS (applied on top of sdk.mk SDK_CFLAGS) ──────────────
CFLAGS  = -Ishim -Icdoom -Iheretic
CFLAGS += -DOF_HERETIC
CFLAGS += -DDISABLE_SDL2MIXER -DDISABLE_SDL2NET
CFLAGS += -DSMP_MAX_VOICES=20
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
# alignment over-pads this app.
CFLAGS += -falign-functions=16 -falign-loops=16

# Note: the Doom core's PERF/TRACES instrumentation knobs are not available
# here — Heretic runs the stock software renderer and does not compile
# r_perf.c (heretic/r_perf.h + of_heretic_compat.c stub it out).

.DEFAULT_GOAL := all

include $(SDK_DIR)/sdk.mk

-include $(APP_OBJS:.o=.d) $(OF_INIT_OBJ:.o=.d) $(OF_SDL2_OBJ:.o=.d)

# ── Execution profile ────────────────────────────────────────────────
# GCC mixes the name of the object file into the profile IDs of static functions, so training and use both give
# the objects the made-up name PGO_KEY + path (-dumpdir); a build does not depend on where the tree lies.
# -MF keeps the dependency files local. A function that has changed since the training is compiled without its
# profile, with a warning.
PGO_DIR := $(CURDIR)/pgo
PGO_KEY := /heretic-profile/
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
	@MISTER_IP="$(MISTER_IP)" $(SDK_DIR)/platforms/$(TARGET)/copy.sh "$(APP)" "$(OBJ_DIR)/app.elf"


# ── MiSTer Downloader DB (mirrors src/doom/Makefile) ─────────────────
MISTER_DB_ID   ?= openfpgaOS/openfpgaos-heretic
MISTER_DB_VER  := $(shell python3 -c "import glob,json;print(json.load(open(sorted(glob.glob('$(DIST)/Cores/*/core.json'))[0]))['core']['metadata']['version'])" 2>/dev/null || echo 0.0.0)
# Asset URLs pin to THIS release stream's own tag: releases/latest is one
# pointer for the whole repo and three cores share it here.
MISTER_DB_BASE_URL ?= https://github.com/openfpgaOS/Doom/releases/download/heretic-mister-v$(MISTER_DB_VER)/
# The DB itself is committed and served via raw — a stable per-game db_url.
MISTER_DB_URL      ?= https://raw.githubusercontent.com/openfpgaOS/Doom/main/releases/mister/heretic.json.zip
MISTER_DB          = $(ROOT)/releases/mister/$(APP).json.zip
MISTER_DB_INI      = $(ROOT)/releases/mister/$(APP).downloader.ini

package: export ASSET_LABEL    = the commercial IWAD
package: export ASSET_EXAMPLES = HERETIC.WAD
ifeq ($(TARGET),mister)
package: game-dist
	@$(ROOT)/scripts/package.sh $(APP)
	@$(SDK_DIR)/platforms/mister/mkdb.py \
	    --staging "$(GAME_STAGE)" --sd-prefix "games/OpenfpgaOS" \
	    --menu-dir "_Computer/_OpenfpgaOS/_$(GAME)" \
	    --base-url "$(MISTER_DB_BASE_URL)" --url-mode flat --db-id "$(MISTER_DB_ID)" \
	    --db-url "$(MISTER_DB_URL)" \
	    --output "$(MISTER_DB)" --ini-out "$(MISTER_DB_INI)"
else
package: all
	@$(ROOT)/scripts/package.sh $(APP)
endif

# ── MiSTer per-game locked distribution ──────────────────────────────
# Mirrors src/doom/Makefile: a read-only boot.vhd shell (the wads), a
# writable saves volume, one .mgl per instance and the loose F-loaded
# engine ELF.  Heretic is a sub-game of this repo, so it gets its own
# GAME name (its own games/OpenfpgaOS/Heretic/ tree and menu folder).
GAME        = Heretic
GAME_INIS   = $(DIST)/Assets/heretic/common
GAME_STAGE  = $(ROOT)/build/mister/$(APP)
GAME_COMMON = $(ROOT)/build/mister/.$(APP)-common
GAME_ELF    = heretic.elf
GAME_CSV    = $(DIST)/mister/external_files.csv
# Explicit shell size: the 48 MB FAT32 floor barely fits the IWAD, leaving no
# room for expansions or PWADs.  Ships gzipped, so the size is nearly free.
GAME_BOOT_MB = 128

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
	@if [ -f "$(GAME_CSV)" ]; then cp "$(GAME_CSV)" "$(GAME_STAGE)/$(GAME)/external_files.csv"; fi
	@rm -rf "$(GAME_COMMON)"
	@echo "  game-dist staged -> $(GAME_STAGE)"

# ── PC build (SDL2) ──────────────────────────────────────────────────
# sdk.mk's generic app_pc rule picks up $(CFLAGS) -- set above -- and
# $(SRCS), so no per-app recipe override is needed.
test: app_pc

clean: sdk-clean
	rm -f $(APP_OBJS:.o=.d) $(OF_INIT_OBJ:.o=.d) $(OF_SDL2_OBJ:.o=.d)
	rm -rf $(OUT) app_pc

.PHONY: all release debug copy package test clean
