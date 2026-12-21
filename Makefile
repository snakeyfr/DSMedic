# DS Medic - build file
#
#   make            build both editions (needs BlocksDS)
#   make twl        TWiLight Menu++ edition  -> build/DSMedic_TWL.nds
#   make pico       Flashcart edition        -> build/DSMedic_Flashcart.nds
#   make test       host unit tests (gcc + AddressSanitizer)
#   make sim        UI simulator scenarios (host, screenshots in build/sim)
#   make check      test + sim + both ROMs
#   make dist       release zip
#
#   make SERVER=http://example.com/dsmedic/   builds the diagnostics server
#                   address into the ROMs (http:// only: the DS has no modern
#                   TLS). Without it, reports wait on the card until a
#                   server= line is added to DSMedic/settings.ini.
#
# SPDX-License-Identifier: MIT

VERSION      := 1.2.0

# ---- toolchain -------------------------------------------------------------
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
BLOCKSDS            ?= $(WONDERFUL_TOOLCHAIN)/thirdparty/blocksds/core
BLOCKSDSEXT         ?= $(WONDERFUL_TOOLCHAIN)/thirdparty/blocksds/external
ARM_NONE_EABI_PATH  ?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/
export BLOCKSDS BLOCKSDSEXT WONDERFUL_TOOLCHAIN

CC       := $(ARM_NONE_EABI_PATH)arm-none-eabi-gcc
SIZE     := $(ARM_NONE_EABI_PATH)arm-none-eabi-size
NDSTOOL  := $(BLOCKSDS)/tools/ndstool/ndstool
HOSTCC   ?= gcc
HOSTCXX  ?= g++
PYTHON   ?= python3

SDK_VERSION := $(shell cat $(BLOCKSDS)/version.txt 2>/dev/null || echo unknown)

# ---- diagnostics server --------------------------------------------------------
SERVER   ?=
ifneq ($(strip $(SERVER)),)
SERVER_DEF := '-DDM_SERVER_URL="$(strip $(SERVER))"'
endif

# ---- flags -----------------------------------------------------------------
WARN     := -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Werror
COMMON   := -std=gnu11 -O2 -g -ffunction-sections -fdata-sections $(WARN) \
            -D__NDS__ -D__BLOCKSDS__ '-DDM_SDK_VERSION="BlocksDS $(SDK_VERSION)"'
ARM9ARCH := -mthumb -mcpu=arm946e-s+nofp -specs=$(BLOCKSDS)/sys/crts/ds_arm9.specs
ARM7ARCH := -mthumb -mcpu=arm7tdmi -specs=$(BLOCKSDS)/sys/crts/ds_arm7.specs
INC      := -isystem $(BLOCKSDS)/libs/libnds/include -isystem $(BLOCKSDS)/libs/dswifi/include \
            -Isrc/core -Isrc/app -Isrc/plat
LIBDIRS  := -L$(BLOCKSDS)/libs/libnds/lib -L$(BLOCKSDS)/libs/dswifi/lib
LIBS9    := -Wl,--start-group -ldswifi9 -lnds9 -lc -Wl,--end-group
LIBS7    := -Wl,--start-group -ldswifi7 -lnds7 -lc -Wl,--end-group

# ---- sources ---------------------------------------------------------------
CORE_SRC := $(sort $(wildcard src/core/*.c))
APP_SRC  := $(sort $(wildcard src/app/*.c)) src/app/gen/assets.c
PLAT_SRC := src/plat/plat_ds.c
ARM7_SRC := arm7/source/main.c src/core/hwinfo.c
ARM9_SRC := $(CORE_SRC) $(APP_SRC) $(PLAT_SRC)

ICON     := assets/icon.png
BANNER_TWL  := DS Medic;System Diagnostic;TWiLight Menu++ Edition
BANNER_PICO := DS Medic;System Diagnostic;Flashcart Edition

ROM_TWL  := build/DSMedic_TWL.nds
ROM_PICO := build/DSMedic_Flashcart.nds

.PHONY: all twl pico test sim emu check check-all dist clean assets testimg fixes

all: twl pico

twl: $(ROM_TWL)
pico: $(ROM_PICO)

# ---- ARM7 (shared by both editions) ----------------------------------------------
ARM7_OBJ := $(patsubst %.c,build/arm7/obj/%.o,$(ARM7_SRC))

build/arm7/obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(COMMON) $(ARM7ARCH) -DARM7 $(INC) -MMD -MP -c $< -o $@

build/arm7/arm7.elf: $(ARM7_OBJ)
	$(CC) $(ARM7ARCH) -Wl,--gc-sections $^ $(LIBDIRS) $(LIBS7) -o $@

# ---- ARM9 per edition ---------------------------------------------------------------
define EDITION
$(1)_OBJ := $$(patsubst %.c,build/$(1)/obj/%.o,$$(ARM9_SRC))

build/$(1)/obj/%.o: %.c
	@mkdir -p $$(dir $$@)
	$$(CC) $$(COMMON) $$(ARM9ARCH) -DARM9 $(2) $$(SERVER_DEF) $$(INC) -MMD -MP -c $$< -o $$@

build/$(1)/obj/src/app/diag_ui.o: build/server.txt

build/$(1)/arm9.elf: $$($(1)_OBJ)
	$$(CC) $$(ARM9ARCH) -Wl,--gc-sections -Wl,-Map,build/$(1)/arm9.map $$^ $$(LIBDIRS) $$(LIBS9) -o $$@

-include $$($(1)_OBJ:.o=.d)
endef

# diag_ui.o is rebuilt when SERVER changes
build/server.txt: FORCE
	@mkdir -p build
	@echo '$(strip $(SERVER))' | cmp -s - $@ || echo '$(strip $(SERVER))' > $@

.PHONY: FORCE
FORCE:

$(eval $(call EDITION,twl,-DDM_EDITION_TWL))
$(eval $(call EDITION,pico,-DDM_EDITION_PICO))
-include $(ARM7_OBJ:.o=.d)

# unit code 2 = runs on DS and DSi (DSi-enhanced header)
$(ROM_TWL): build/twl/arm9.elf build/arm7/arm7.elf $(ICON)
	$(NDSTOOL) -c $@ -7 build/arm7/arm7.elf -9 build/twl/arm9.elf -b $(ICON) "$(BANNER_TWL)" -uc 2
	$(SIZE) build/twl/arm9.elf build/arm7/arm7.elf

$(ROM_PICO): build/pico/arm9.elf build/arm7/arm7.elf $(ICON)
	$(NDSTOOL) -c $@ -7 build/arm7/arm7.elf -9 build/pico/arm9.elf -b $(ICON) "$(BANNER_PICO)" -uc 2
	$(SIZE) build/pico/arm9.elf

# ---- generated assets (fonts, logo, icon) ---------------------------------------------
assets:
	$(PYTHON) tools/gen_assets.py .

# ---- built-in fixes list (tools/fixes.txt -> src/core/fixes_builtin.c) ---------------
fixes:
	$(PYTHON) tools/gen_fixes.py

# ---- host tests -----------------------------------------------------------------------
HOST_CFLAGS := -std=gnu11 -g -O1 -Wall -Wextra -Wno-format-truncation -Wno-unused-parameter \
               -fsanitize=address,undefined -fno-omit-frame-pointer
HOST_INC    := -Isrc/core -Itests/unit

build/host/unittest: $(CORE_SRC) $(wildcard tests/unit/*.c tests/unit/*.h tests/unit/*.inc)
	@mkdir -p build/host
	$(HOSTCC) $(HOST_CFLAGS) $(HOST_INC) $(CORE_SRC) tests/unit/*.c -o $@

testimg:
	@mkdir -p build/testimg
	$(PYTHON) tests/tools/mkimages.py build/testimg
	$(PYTHON) tests/tools/mknand.py build/testimg

test: build/host/unittest testimg
	@ASAN_OPTIONS=detect_leaks=1 ./build/host/unittest > build/host/unittest.txt 2>&1; rc=$$?; \
		cat build/host/unittest.txt; exit $$rc

# UI simulator: the real application code on the PC with a scripted console
SIM_SRC := $(CORE_SRC) $(sort $(wildcard src/app/*.c)) src/app/gen/assets.c src/plat/plat_host.c

build/host/dsmedic_sim_%: $(SIM_SRC) $(wildcard src/*/*.h)
	@mkdir -p build/host
	$(HOSTCC) $(HOST_CFLAGS) -DDM_SIM -DDM_EDITION_$(shell echo $* | tr a-z A-Z) -Isrc/core -Isrc/app -Isrc/plat \
		$(SIM_SRC) -o $@

sim: build/host/dsmedic_sim_twl build/host/dsmedic_sim_pico testimg
	$(PYTHON) tests/sim/run_scenarios.py build/host build/sim

# Emulator tests: the real ROMs booted in melonDS (DS mode, DLDI SD card).
# tests/emu/build_melonds.sh fetches melonDS and builds its core library.
MELONDS     ?= deps/melonDS
MELONDS_LIB := $(MELONDS)/build/src/libcore.a $(MELONDS)/build/src/teakra/src/libteakra.a
MELONDS_DEF  = $(shell sed -n 's/^CXX_DEFINES = //p' $(MELONDS)/build/src/CMakeFiles/core.dir/flags.make 2>/dev/null)
EMU_LIBS    := -lz -lpthread -lm $(if $(filter Linux,$(shell uname -s)),-lrt)

$(MELONDS_LIB):
	sh tests/emu/build_melonds.sh $(MELONDS)

build/emu/emu_harness: tests/emu/emu_harness.cpp $(MELONDS_LIB)
	@mkdir -p build/emu
	$(HOSTCXX) -std=gnu++17 -O2 -fwrapv -Wall -Wextra -Wno-unused-parameter $(MELONDS_DEF) \
		-isystem $(MELONDS)/src -isystem $(MELONDS)/build/src -isystem $(MELONDS)/src/teakra/include \
		$< $(MELONDS_LIB) $(EMU_LIBS) -o $@

emu: build/emu/emu_harness all testimg
	$(PYTHON) tests/emu/run_emu.py build/emu/emu_harness build build/emu/out

check: test sim all

check-all: check emu

# ---- release ----------------------------------------------------------------------------
dist: all
	$(PYTHON) tools/make_dist.py $(VERSION)

clean:
	rm -rf build
