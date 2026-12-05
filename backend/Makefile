# DockPerf's backend plugin, build/dockperf.nso. Run from the repository root:
#   make -C backend DEVKITPRO=/opt/devkitpro
.DEFAULT_GOAL := all

DEVKITPRO ?= /opt/devkitpro
DEVKITA64 ?= $(DEVKITPRO)/devkitA64
CPU_MK := $(DEVKITPRO)/libounce/switch2_cpu.mk
ifeq ($(wildcard $(CPU_MK)),)
$(error Missing $(CPU_MK). Set DEVKITPRO to an ounce-devkit installation)
endif
include $(CPU_MK)

# The devkit's libkaihen predates ro:dmnt's application memory commands; its headers are
# inline-only, so the reference checkout's newer ones are used. The plugin runtime is unchanged.
KAIHEN_INCLUDE ?= ../third_party/kaihen/libkaihen/include

TARGET := dockperf
BUILD := build
SOURCES := main config hold policy logsink seen
CC := $(DEVKITA64)/bin/aarch64-none-elf-gcc
ELF2NSO := $(DEVKITPRO)/tools/bin/elf2nso
ARCH := $(SWITCH2_CPU) -mtp=soft -fPIE
CPPFLAGS += -D__SWITCH__ -D__SWITCH2__ -I../common -I$(KAIHEN_INCLUDE) \
    -I$(DEVKITPRO)/portlibs/switch2/include -I$(DEVKITPRO)/libounce/include
CFLAGS += $(ARCH) -std=gnu11 -O2 -Wall -Wextra -Wformat=2 -Werror \
    -ffunction-sections -fdata-sections -MMD -MP
LDFLAGS += $(ARCH) -specs=$(DEVKITPRO)/libounce/switch.specs -Wl,--gc-sections
LDLIBS += -L$(DEVKITPRO)/portlibs/switch2/lib -L$(DEVKITPRO)/libounce/lib \
    -lkaihen_plugin -lounce_core

OBJECTS := $(SOURCES:%=$(BUILD)/%.o)

all: $(BUILD)/$(TARGET).nso

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: source/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/$(TARGET).nso: $(BUILD)/$(TARGET).elf
	$(ELF2NSO) $< $@

clean:
	rm -rf $(BUILD)

-include $(OBJECTS:.o=.d)
.PHONY: all clean
