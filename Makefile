# DS Medic - build file
#
#   make            build all three (needs BlocksDS)
#   make twl        TWiLight Menu++ build  -> build/DSMedic_TWL.nds
#   make pico       DSpico build           -> build/DSMedic_DSpico.nds
#   make flash      Flashcart build        -> build/DSMedic_Flashcart.nds
#   make test       host unit tests (gcc + AddressSanitizer)
#   make sim        UI simulator scenarios (host, screenshots in build/sim)
#   make server-test  the public server's tests, and the app against it (Node)
#   make emu        the real ROMs in melonDS; make armtest: unit tests in it
#   make emu-online the real ROMs online in melonDS, with the server's code
#   make check      test + sim + the ROMs; make check-all: all of the above
#   make dist       release zip
#   make lang       lang/*.po made to fit the texts in the code
#
#   make SERVER=http://example.com/ SERVER_KEY=<64 hex digits> SERVER_SIGN_KEY=<64 hex digits>
#                   builds another DS Medic server into the ROMs, with its two
#                   public keys (http:// only: the DS has no modern TLS, so
#                   DS Medic encrypts with the first key itself). SERVER=
#                   builds them without a server: reports then wait on the
#                   card until server= is set in DSMedic/settings.ini.
#
# SPDX-License-Identifier: MIT

# The day of this version, whose number is in src/core/common/dm_common.h. DS Medic shows it as the day it was built,
# instead of the real one: so whoever builds the same source with the same BlocksDS gets the same files, byte for byte
# (BUILDING.md).
VERSION_DATE := 2026-12-28

# ---- toolchain -------------------------------------------------------------
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
BLOCKSDS            ?= $(WONDERFUL_TOOLCHAIN)/thirdparty/blocksds/core
BLOCKSDSEXT         ?= $(WONDERFUL_TOOLCHAIN)/thirdparty/blocksds/external
ARM_NONE_EABI_PATH  ?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/
export BLOCKSDS BLOCKSDSEXT WONDERFUL_TOOLCHAIN

CC       := $(ARM_NONE_EABI_PATH)arm-none-eabi-gcc
SIZE     := $(ARM_NONE_EABI_PATH)arm-none-eabi-size
NM       := $(ARM_NONE_EABI_PATH)arm-none-eabi-nm
NDSTOOL  := $(BLOCKSDS)/tools/ndstool/ndstool
HOSTCC   ?= gcc
HOSTCXX  ?= g++
PYTHON   ?= python3

# what the compiler takes for __DATE__
export SOURCE_DATE_EPOCH := $(shell $(PYTHON) -c \
    "import calendar, time; print(calendar.timegm(time.strptime('$(VERSION_DATE)', '%Y-%m-%d')))")

SDK_VERSION := $(shell cat $(BLOCKSDS)/version.txt 2>/dev/null || echo unknown)

# ---- the DS Medic server ---------------------------------------------------
# Its address and two public keys (server/README.md). None is a secret:
# SERVER_KEY locks what is sent, and only the server can open it.
# SERVER_SIGN_KEY shows that a text was signed by the server.
SERVER          ?= http://dsmedic.excellent-lavender.workers.dev/
SERVER_KEY      ?= de79b4143cd2b51670e247023b0ec715b9b48479cd638cdd63c1d326f1ce2d3b
SERVER_SIGN_KEY ?= f787373b1d8b30edbf4204235652f72fd6242aa309eaaff2c6efd0ea365729cc
SERVER_ALL := $(strip $(SERVER)) $(strip $(SERVER_KEY)) $(strip $(SERVER_SIGN_KEY))
SERVER_DEF := '-DDM_SERVER_URL="$(strip $(SERVER))"' '-DDM_SERVER_KEY="$(strip $(SERVER_KEY))"' \
              '-DDM_SERVER_SIGN_KEY="$(strip $(SERVER_SIGN_KEY))"'

# every folder of src/core that has a header
CORE_INC := $(addprefix -I,$(sort $(patsubst %/,%,$(dir $(wildcard src/core/*/*.h)))))

# libraries by others, unchanged: each folder's README.md says what it is and where it is from
THIRD     := src/third_party
THIRD_INC := $(patsubst %/,-I%,$(sort $(dir $(wildcard $(THIRD)/*/*.h))))
THIRD_SRC := $(sort $(wildcard $(THIRD)/*/*.c))
# KISS FFT counts in whole numbers of 32 bits: the DS has no unit for others
THIRD_DEF := -DFIXED_POINT=32

# ---- flags -----------------------------------------------------------------
WARN     := -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Werror
COMMON   := -std=gnu11 -O2 -g -ffunction-sections -fdata-sections $(WARN) \
            -D__NDS__ -D__BLOCKSDS__ $(THIRD_DEF) '-DDM_SDK_VERSION="BlocksDS $(SDK_VERSION)"'
ARM9ARCH := -mthumb -mcpu=arm946e-s+nofp -specs=$(BLOCKSDS)/sys/crts/ds_arm9.specs
ARM7ARCH := -mthumb -mcpu=arm7tdmi -specs=$(BLOCKSDS)/sys/crts/ds_arm7.specs
INC      := -isystem $(BLOCKSDS)/libs/libnds/include -isystem $(BLOCKSDS)/libs/dswifi/include \
            $(CORE_INC) -Isrc/app -Isrc/plat $(THIRD_INC)
LIBDIRS  := -L$(BLOCKSDS)/libs/libnds/lib -L$(BLOCKSDS)/libs/dswifi/lib
LIBS9    := -Wl,--start-group -ldswifi9 -lnds9 -lc -lm -Wl,--end-group
LIBS7    := -Wl,--start-group -ldswifi7 -lnds7 -lc -Wl,--end-group

# ---- sources ---------------------------------------------------------------
CORE_SRC := $(sort $(wildcard src/core/*/*.c))
APP_SRC  := $(sort $(wildcard src/app/*.c src/app/*/*.c))
PLAT_SRC := $(sort $(wildcard src/plat/ds/*.c))
# the app's texts in other languages: made from lang/*.po
LANG_SRC := build/gen/lang_data.c
ARM7_SRC := arm7/source/main.c arm7/source/wifi.c src/core/console/hwinfo.c
ARM9_SRC := $(CORE_SRC) $(LANG_SRC) $(APP_SRC) $(PLAT_SRC) $(THIRD_SRC)

# the three builds: src/app/app.h says what each is for
ICON_TWL   := assets/icon.png
ICON_PICO  := assets/icon_dspico.png
ICON_FLASH := assets/icon_flashcart.png
BANNER_TWL   := DS Medic;System Diagnostic;TWiLight Menu++ build
BANNER_PICO  := DS Medic;System Diagnostic;DSpico build
BANNER_FLASH := DS Medic;System Diagnostic;Flashcart build

ROM_TWL   := build/DSMedic_TWL.nds
ROM_PICO  := build/DSMedic_DSpico.nds
ROM_FLASH := build/DSMedic_Flashcart.nds

.PHONY: all twl pico flash test sim sim-lang server-test emu emu-dsi emu-online armtest random emu-random fuzz check check-all dist clean assets testimg fixes lang

all: twl pico flash

twl: $(ROM_TWL)
pico: $(ROM_PICO)
flash: $(ROM_FLASH)

, := ,

# ---- ARM7 (the same in every build) ----------------------------------------------
ARM7_OBJ := $(patsubst %.c,build/arm7/obj/%.o,$(ARM7_SRC))

build/arm7/obj/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(COMMON) $(ARM7ARCH) -DARM7 $(INC) -MMD -MP -c $< -o $@

# these calls inside DSWiFi go through arm7/source/wifi.c
ARM7_WRAP := Wifi_NTR_Start Wifi_NTR_Stop Wifi_TWL_Stop

build/arm7/arm7.elf: $(ARM7_OBJ)
	$(CC) $(ARM7ARCH) -Wl,--gc-sections $(addprefix -Wl$(,)--wrap=,$(ARM7_WRAP)) $^ $(LIBDIRS) $(LIBS7) -o $@

# ---- ARM9 per build -----------------------------------------------------------------
# and these through src/plat/ds/lwip_fixes.c: IPv6 stays off, and DSWiFi's own
# thread takes lwIP's lock, which it only does by itself since BlocksDS 2.1.0
ARM9_WRAP := wifi_get_ip6 dhcp6_enable_stateless netif_create_ip6_linklocal_address
ifneq ($(filter v2.0.%,$(SDK_VERSION)),)
ARM9_WRAP += ethernet_input sys_check_timeouts sys_mutex_lock sys_mutex_unlock
COMMON    += -DDM_LWIP_NEEDS_LOCK
endif

define EDITION
$(1)_OBJ := $$(patsubst %.c,build/$(1)/obj/%.o,$$(ARM9_SRC))

build/$(1)/obj/%.o: %.c Makefile
	@mkdir -p $$(dir $$@)
	$$(CC) $$(COMMON) $$(ARM9ARCH) -DARM9 $(2) $$(SERVER_DEF) $$(INC) -MMD -MP -c $$< -o $$@

build/$(1)/obj/src/app/online/server.o: build/server.txt

# their warnings are not ours to mend
build/$(1)/obj/$(THIRD)/%.o: COMMON += -w

# ARM instructions multiply 32 x 32 to 64 bits at once and rotate for nothing, Thumb ones do not
build/$(1)/obj/$(THIRD)/monocypher/%.o build/$(1)/obj/$(THIRD)/kissfft/%.o build/$(1)/obj/src/core/common/hash.o: ARM9ARCH += -marm

build/$(1)/arm9.elf: $$($(1)_OBJ)
	$$(CC) $$(ARM9ARCH) -Wl,--gc-sections $(addprefix -Wl$(,)--wrap=,$(ARM9_WRAP)) -Wl,-Map,build/$(1)/arm9.map $$^ $$(LIBDIRS) $$(LIBS9) -o $$@

-include $$($(1)_OBJ:.o=.d)
endef

# server.o is rebuilt when the server or a key changes
build/server.txt: FORCE
	@mkdir -p build
	@echo '$(SERVER_ALL)' | cmp -s - $@ || echo '$(SERVER_ALL)' > $@

.PHONY: FORCE
FORCE:

$(eval $(call EDITION,twl,-DDM_EDITION_TWL))
$(eval $(call EDITION,pico,-DDM_EDITION_DSPICO))
$(eval $(call EDITION,flash,-DDM_EDITION_FLASHCART))
-include $(ARM7_OBJ:.o=.d)

# unit code 2 = runs on DS and DSi (DSi-enhanced header). The Flashcart build
# has it too: started in DSi mode, it can say which build does more there.
define ROM
$(ROM_$(1)): build/$(2)/arm9.elf build/arm7/arm7.elf $(ICON_$(1))
	@$$(PYTHON) tests/tools/check_wraps.py $$(NM) build/arm7/arm7.elf $$(ARM7_WRAP)
	@$$(PYTHON) tests/tools/check_wraps.py $$(NM) build/$(2)/arm9.elf $$(ARM9_WRAP)
	$$(NDSTOOL) -c $$@ -7 build/arm7/arm7.elf -9 build/$(2)/arm9.elf -b $(ICON_$(1)) "$(BANNER_$(1))" -uc 2
	$$(SIZE) build/$(2)/arm9.elf build/arm7/arm7.elf
endef
$(eval $(call ROM,TWL,twl))
$(eval $(call ROM,PICO,pico))
$(eval $(call ROM,FLASH,flash))

# ---- generated assets (fonts, logo, icon) ---------------------------------------------
assets:
	$(PYTHON) tools/gen_assets.py .

# ---- other languages (lang/*.po) --------------------------------------------------------
$(LANG_SRC): tools/lang.py $(wildcard lang/*)
	@mkdir -p $(dir $@)
	$(PYTHON) tools/lang.py build $@

# after a text in the code changed: puts the new ones into lang/*.po
lang:
	$(PYTHON) tools/lang.py update

# ---- built-in fixes list (tools/fixes.txt -> src/core/online/fixes_builtin.c) ---------------
fixes:
	$(PYTHON) tools/gen_fixes.py

# ---- host tests -----------------------------------------------------------------------
HOST_CFLAGS := -std=gnu11 -g -O1 -Wall -Wextra -Wno-format-truncation -Wno-unused-parameter $(THIRD_DEF) \
               -fsanitize=address,undefined -fno-omit-frame-pointer
HOST_INC    := $(CORE_INC) $(THIRD_INC) -Itests/unit

# One compiler run per file, so that make -j uses every core and only what
# changed is built again.
UNIT_OBJ := $(patsubst %.c,build/host/unit/%.o,$(CORE_SRC) $(LANG_SRC) $(THIRD_SRC) src/app/ui/look.c \
              $(sort $(wildcard tests/unit/*.c)))
build/host/unit/src/app/ui/look.o build/host/unit/tests/unit/test_look.o: HOST_INC += -Isrc/app -Isrc/plat

build/host/unit/%.o: %.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) $(HOST_INC) -MMD -MP -c $< -o $@

build/host/unittest: $(UNIT_OBJ)
	$(HOSTCC) $(HOST_CFLAGS) $^ -lm -o $@

-include $(UNIT_OBJ:.o=.d)

testimg:
	@mkdir -p build/testimg
	$(PYTHON) tests/tools/mkimages.py build/testimg
	$(PYTHON) tests/tools/mknand.py build/testimg

test: build/host/unittest testimg
	@ASAN_OPTIONS=detect_leaks=1 python3 tests/unit/run.py build/host/unittest > build/host/unittest.txt 2>&1; rc=$$?; \
		cat build/host/unittest.txt; exit $$rc
	@$(PYTHON) tests/tools/check_texts.py
	@$(PYTHON) tests/tools/check_docs.py
	@$(PYTHON) tests/tools/check_built_in.py
	@$(PYTHON) tools/lang.py check

# Tests with broken data (tests/fuzz/fuzz.h): needs clang with its libFuzzer. FUZZ_SECONDS: how long each part runs.
FUZZ_CC      ?= clang
FUZZ_SECONDS ?= 30
FUZZ_CFLAGS  := -std=gnu11 -g -O2 -Wall -Wextra -Wno-unused-parameter -fno-omit-frame-pointer $(THIRD_DEF) \
                -fsanitize=address,undefined -fno-sanitize-recover=undefined
FUZZ_OBJ := $(patsubst %.c,build/host/fuzz/%.o,$(CORE_SRC) $(LANG_SRC) $(THIRD_SRC) tests/unit/helpers.c tests/unit/rig.c \
              $(sort $(wildcard tests/fuzz/*.c)))

build/host/fuzz/%.o: %.c
	@mkdir -p $(dir $@)
	$(FUZZ_CC) $(FUZZ_CFLAGS) -fsanitize=fuzzer-no-link $(HOST_INC) -MMD -MP -c $< -o $@

build/host/fuzzer: $(FUZZ_OBJ)
	$(FUZZ_CC) $(FUZZ_CFLAGS) -fsanitize=fuzzer $^ -lm -o $@

-include $(FUZZ_OBJ:.o=.d)

fuzz: build/host/fuzzer testimg
	$(PYTHON) tests/fuzz/run.py build/host/fuzzer build/fuzz --seconds $(FUZZ_SECONDS)

# UI simulator: the real application code on the PC with a scripted console
SIM_SRC := $(CORE_SRC) $(LANG_SRC) $(THIRD_SRC) $(APP_SRC) $(sort $(wildcard src/plat/sim/*.c))

define SIMULATOR
SIM_$(1)_OBJ := $$(patsubst %.c,build/host/sim_$(1)/%.o,$$(SIM_SRC))

build/host/sim_$(1)/%.o: %.c Makefile
	@mkdir -p $$(dir $$@)
	$$(HOSTCC) $$(HOST_CFLAGS) $$(TROUBLE) -DDM_SIM $(2) $$(CORE_INC) -Isrc/app -Isrc/plat $$(THIRD_INC) -MMD -MP -c $$< -o $$@

# memory and files that can fail
$$(filter build/host/sim_$(1)/src/app/% build/host/sim_$(1)/src/core/%,$$(SIM_$(1)_OBJ)): TROUBLE := -include src/plat/sim/trouble.h

# a NAND backup hashes 240 MB, three times (the unit tests check this file with the sanitizers)
build/host/sim_$(1)/src/core/common/hash.o: HOST_CFLAGS += -O2 -fno-sanitize=all

build/host/dsmedic_sim_$(1): $$(SIM_$(1)_OBJ)
	$$(HOSTCC) $$(HOST_CFLAGS) $$^ -lm -o $$@

-include $$(SIM_$(1)_OBJ:.o=.d)
endef
$(eval $(call SIMULATOR,twl,-DDM_EDITION_TWL))
$(eval $(call SIMULATOR,pico,-DDM_EDITION_DSPICO))
$(eval $(call SIMULATOR,flash,-DDM_EDITION_FLASHCART))
SIMS := $(foreach b,twl pico flash,build/host/dsmedic_sim_$(b))

sim: $(SIMS) testimg
	$(PYTHON) tests/sim/run_scenarios.py build/host build/sim

# The same screens in the other languages: does every text fit where it is shown?
sim-lang: $(SIMS) testimg
	for l in fr de it es; do $(PYTHON) tests/sim/run_scenarios.py build/host build/sim_$$l --lang $$l || exit 1; done

# Pretend users who press and tap at random. RANDOM_RUNS: how many.
RANDOM_RUNS ?= 200
random: $(SIMS) testimg
	$(PYTHON) tests/sim/run_random.py build/host build/random --runs $(RANDOM_RUNS)

# ... and with the real .nds files in the emulator
emu-random: build/emu/emu_harness all testimg
	$(PYTHON) tests/emu/run_random.py build/emu/emu_harness build build/emu/random --runs $(RANDOM_RUNS)

# The public server (server/): its own tests, then the app's real code against
# the real server code. Needs Node.js 22 or later.
server/node_modules:
	cd server && npm ci --no-audit --no-fund

server-test: $(SIMS) testimg | server/node_modules
	cd server && npm test --silent
	$(PYTHON) tests/sim/run_server.py build/host build/server_test

# Emulator tests: the real ROMs booted in melonDS (emu: DS mode, card in a flashcart).
# tests/emu/build_melonds.sh fetches melonDS and builds its core library.
MELONDS     ?= deps/melonDS
MELONDS_LIB := $(MELONDS)/build/src/libcore.a $(MELONDS)/build/src/teakra/src/libteakra.a \
               $(MELONDS)/build/slirp/libslirp.a
MELONDS_INC := -isystem $(MELONDS)/src -isystem $(MELONDS)/build/src -isystem $(MELONDS)/src/teakra/include \
               -isystem $(MELONDS)/src/net/libslirp/src -isystem $(MELONDS)/build/slirp
MELONDS_DEF  = $(shell sed -n 's/^CXX_DEFINES = //p' $(MELONDS)/build/src/CMakeFiles/core.dir/flags.make 2>/dev/null)
EMU_LIBS    := -lz -lpthread -lm $(if $(filter Linux,$(shell uname -s)),-lrt)

$(MELONDS_LIB):
	sh tests/emu/build_melonds.sh $(MELONDS)

# melonDS's side of the network, made to ask the harness where a name leads
build/emu/Net_Slirp.o: $(MELONDS_LIB)
	@mkdir -p build/emu
	$(HOSTCXX) -std=gnu++17 -O2 -w $(MELONDS_DEF) $(MELONDS_INC) -Dgetaddrinfo=harness_getaddrinfo \
		-include $(MELONDS)/src/net/libslirp/src/libslirp.h -Dslirp_new=harness_slirp_new \
		-c $(MELONDS)/src/net/Net_Slirp.cpp -o $@

# A function that melonDS's free DSi boot ROM lacks, as bytes for the harness (tests/emu/bios_sha1.c says why).
build/emu/bios_sha1.h: tests/emu/bios_sha1.c
	@mkdir -p $(@D)
	$(CC) -mcpu=arm7tdmi -marm -Os -Wall -Wextra -ffreestanding -fno-toplevel-reorder \
		-fno-tree-loop-distribute-patterns -nostdlib -Wl,-Ttext=0x2100,-e,0x2100 $< -o $(@:.h=.elf)
	$(ARM_NONE_EABI_PATH)arm-none-eabi-objcopy -O binary $(@:.h=.elf) $(@:.h=.bin)
	$(PYTHON) -c "d = open('$(@:.h=.bin)', 'rb').read(); print('{', ', '.join(map(str, d)), '}')" > $@

HARNESS_OBJ := $(patsubst tests/emu/harness/%.cpp,build/emu/harness/%.o,$(sort $(wildcard tests/emu/harness/*.cpp)))

build/emu/harness/%.o: tests/emu/harness/%.cpp $(MELONDS_LIB) build/emu/bios_sha1.h
	@mkdir -p $(@D)
	$(HOSTCXX) -std=gnu++17 -O2 -fwrapv -Wall -Wextra -Wno-unused-parameter $(MELONDS_DEF) $(MELONDS_INC) -Ibuild/emu \
		-MMD -MP -c $< -o $@

build/emu/harness/nandchip.o: MELONDS_DEF += -fno-access-control # it works inside melonDS's SD controller

build/emu/emu_harness: $(HARNESS_OBJ) build/emu/Net_Slirp.o $(MELONDS_LIB)
	$(HOSTCXX) $^ $(EMU_LIBS) -o $@

-include $(HARNESS_OBJ:.o=.d)

emu: build/emu/emu_harness all testimg
	$(PYTHON) tests/emu/run_emu.py build/emu/emu_harness build build/emu/out

# ... in DSi mode, on a made-up DSi: needs no file of a real console
emu-dsi: build/emu/emu_harness all testimg
	$(PYTHON) tests/emu/run_dsi.py build/emu/emu_harness build build/emu/dsi

# ... and online, with the server's real code in a small internet on this PC
emu-online: build/emu/emu_harness all testimg | server/node_modules
	$(PYTHON) tests/emu/run_online.py build/emu/emu_harness build build/emu/online

# The unit tests that need no disk images on the DS's own processor, in
# melonDS too. build/armtest.nds also runs on a real console, but shows
# nothing there: it reports to the emulator.
ARMTEST_SRC := $(CORE_SRC) $(LANG_SRC) $(THIRD_SRC) tests/arm/main.c tests/unit/helpers.c \
               $(shell sed -n 's|^SUITE(\(.*\)_tests)|tests/unit/test_\1.c|p' tests/arm/suites.inc)
ARMTEST_OBJ := $(patsubst %.c,build/armtest/obj/%.o,$(ARMTEST_SRC))

build/armtest/obj/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(COMMON) $(ARM9ARCH) -Wno-error -DARM9 -Itests/arm -Itests/unit $(INC) -MMD -MP -c $< -o $@

build/armtest/obj/$(THIRD)/%.o: COMMON += -w
build/armtest/obj/$(THIRD)/monocypher/%.o build/armtest/obj/$(THIRD)/kissfft/%.o build/armtest/obj/src/core/common/hash.o: ARM9ARCH += -marm

build/armtest.nds: $(ARMTEST_OBJ) build/arm7/arm7.elf $(ICON_TWL)
	$(CC) $(ARM9ARCH) -Wl,--gc-sections $(ARMTEST_OBJ) $(LIBDIRS) $(LIBS9) -o build/armtest/arm9.elf
	$(NDSTOOL) -c $@ -7 build/arm7/arm7.elf -9 build/armtest/arm9.elf -b $(ICON_TWL) "DS Medic;Unit tests;" -uc 0

-include $(ARMTEST_OBJ:.o=.d)

armtest: build/emu/emu_harness build/armtest.nds
	$(PYTHON) tests/emu/run_arm.py build/emu/emu_harness build/armtest.nds build/armtest/out

check: test sim all

check-all: check sim-lang server-test emu emu-dsi emu-online armtest

# ---- release ----------------------------------------------------------------------------
# make dist BRANCH=beta makes a version for the Beta branch
BRANCH ?= main
dist: all
	$(PYTHON) tools/make_dist.py $(BRANCH)

clean:
	rm -rf build
