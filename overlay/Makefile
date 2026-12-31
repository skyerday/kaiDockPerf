# DockPerf's Ultrahand overlay, dockperf.ovl, for Switch 2 only. Built with libultrahand
# (third_party/libultrahand). Run from the repository root:
#   make -C overlay DEVKITPRO=/opt/devkitpro
.SUFFIXES:
DEVKITPRO ?= /opt/devkitpro
export DEVKITPRO
TOPDIR ?= $(CURDIR)
SWITCH2 := 1
ULTRA := ../third_party/libultrahand
include $(TOPDIR)/$(ULTRA)/ultrahand_rules.mk

# The release's version, in the nacp and in the overlay's title. tools/release.sh passes it.
VERSION ?= 0.6.0
export VERSION
APP_TITLE := DockPerf
APP_AUTHOR := kaiDockPerf
APP_VERSION := $(VERSION)
TARGET := dockperf
BUILD := build
NO_ICON := 1
# What ultrahand.mk would set, which works only for a libultrahand below this folder.
ULTRA_SIGNATURE := ULTR2
SOURCES := source $(ULTRA)/common $(ULTRA)/libultra/source $(ULTRA)/libtesla/source
INCLUDES := ../common $(ULTRA)/common $(ULTRA)/libultra/include $(ULTRA)/libtesla/include

ARCH := -march=armv8-a+simd+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE # ultrahand_switch2.mk changes it
CFLAGS := -Wall -Os -ffunction-sections -fdata-sections -fomit-frame-pointer -fno-strict-aliasing \
    $(ARCH) $(INCLUDE) -D__SWITCH__ -DAPP_VERSION=\"$(APP_VERSION)\" -DUSE_EXCEPTION_WRAP=1
CXXFLAGS := $(CFLAGS) -std=c++23 -fno-exceptions -fno-rtti -fno-unwind-tables -fno-asynchronous-unwind-tables \
    -ffast-math -Wno-dangling-else -flto=$(ULTRA_NPROC)
ASFLAGS := $(ARCH)
LDFLAGS = -specs=$(DEVKITPRO)/libnx/switch.specs $(ARCH) -Wl,-Map,$(notdir $*.map) \
    -Wl,--gc-sections -Wl,--as-needed -flto=$(ULTRA_NPROC) -fuse-linker-plugin \
    -Wl,-wrap,__cxa_throw -Wl,-wrap,_Unwind_Resume -Wl,-wrap,__gxx_personality_v0
LIBS := -lcurl -lz -lminizip -lmbedtls -lmbedx509 -lmbedcrypto -lnx
include $(TOPDIR)/$(ULTRA)/ultrahand_switch2.mk
LIBDIRS := $(PORTLIBS) $(LIBNX)
include $(TOPDIR)/$(ULTRA)/ultrahand_overlay.mk
