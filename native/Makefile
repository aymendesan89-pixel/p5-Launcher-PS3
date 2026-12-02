# PS3 PSL1GHT project Makefile
# Requires PS3DEV and PSL1GHT to point to a working PS3DEV installation.

.SUFFIXES:

TARGET := launcher
OFILES := main.o
TITLE := PS5 Style Launcher
APPID := P5L000001
CONTENTID := UP0001-$(APPID)_00-0000000000000000
BUILDDIR := build
CFLAGS += -std=gnu99 -Wall -I$(PS3DEV)/ppu/include
LDFLAGS += $(MACHDEP)
LIBS := -lio -lsysutil -lsysmodule -llv2 -lm
LIBPATHS := -L$(PORTLIBS)/lib $(LIBPSL1GHT_LIB)
PKGFILES := pkgfiles

include $(PSL1GHT)/ppu_rules

# GNU make predefines LD=ld; PSL1GHT's `?=` cannot override that built-in.
# Force the PowerPC toolchain linker so PPU objects are not passed to host ld.
LD := $(PREFIX)gcc

.PHONY: all pkg clean
all: $(TARGET).self

pkg: $(TARGET).pkg

clean:
	rm -f $(OFILES) $(TARGET).elf $(TARGET).self $(TARGET).fake.self $(TARGET).pkg $(TARGET).gnpdrm.pkg
	rm -rf $(BUILDDIR)
