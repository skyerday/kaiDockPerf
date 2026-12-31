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

# The headers are third_party/kaihen's. -lkaihen_plugin is the devkit's, so the image must have
# the same checkout's libkaihen installed: tools/devkit-image.sh builds it.
KAIHEN_INCLUDE ?= ../third_party/kaihen/libkaihen/include

TARGET := dockperf
BUILD := build
SOURCES := main app config hold policy logsink seen exceptions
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
