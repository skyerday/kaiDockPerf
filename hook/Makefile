# SPDX-License-Identifier: GPL-2.0-only
# DockPerf's in-game module, build/subsdk: it replaces kaiHEN's attach module at
# sdmc:/kaihen/bin/attach/subsdk. Built as kaiHEN's attach is. Run from the repository root:
#   make -C hook DEVKITPRO=/opt/devkitpro
DEVKITPRO ?= /opt/devkitpro
LIBOUNCE ?= $(DEVKITPRO)/libounce
KAIHEN_INCLUDE ?= ../third_party/kaihen/libkaihen/include
include $(LIBOUNCE)/switch2_cpu.mk
PREFIX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
OUT := build
ARCH := $(SWITCH2_CPU) -mtp=soft -fPIC
# kaiHEN's attach module's frame counter is built from the checkout (fps.c, fps.h), and its core
# sampler is carried in source/sampler.c: the module replaces attach and keeps all its work.
KAIHEN_ATTACH ?= ../third_party/kaihen/attach/source
CFLAGS := $(ARCH) -std=gnu11 -O2 -Wall -Wextra -Werror -fvisibility=hidden \
    -ffunction-sections -fno-stack-protector -MMD -MP \
    -D__SWITCH__ -D__SWITCH2__ -I../common -I$(KAIHEN_INCLUDE) -I$(KAIHEN_ATTACH) -I$(LIBOUNCE)/include
OBJECTS := $(OUT)/crt0.o $(OUT)/hook.o $(OUT)/sampler.o $(OUT)/fps.o

all: $(OUT)/subsdk

$(OUT):
	mkdir -p $@

$(OUT)/%.o: source/%.c | $(OUT)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

$(OUT)/%.o: source/%.s | $(OUT)
	$(PREFIX)gcc $(ARCH) -c $< -o $@

$(OUT)/fps.o: $(KAIHEN_ATTACH)/fps.c | $(OUT)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

# A shared object without startup files. rtld relocates it, binds its imports from the game's
# SDK and runs dockperfHookInit as its DT_INIT. The static libraries' symbols stay local.
$(OUT)/hook.elf: $(OBJECTS) hook.ld
	$(PREFIX)gcc $(ARCH) -nostartfiles -shared -Wl,-T,hook.ld -Wl,--gc-sections \
	    -Wl,-z,text -Wl,--build-id=sha1 -Wl,--hash-style=sysv -Wl,-init=dockperfHookInit \
	    -Wl,-Bsymbolic -Wl,--exclude-libs=ALL \
	    $(OBJECTS) -L$(LIBOUNCE)/lib -lounce_core -lc -lgcc -o $@

$(OUT)/subsdk: $(OUT)/hook.elf
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

clean:
	rm -rf $(OUT)

-include $(OUT)/*.d

.PHONY: all clean
