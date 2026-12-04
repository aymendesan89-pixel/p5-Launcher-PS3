.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "PSL1GHT must be set in the environment.")
endif

include $(PSL1GHT)/ppu_rules

TARGET := rsx-smoke
BUILD := build
SOURCE := .
INCLUDE :=
DATA :=
LIBS := -lgcm_sys -lrsx -lio -lsysutil -lsysmodule -llv2 -lm

TITLE := PS3 RSX Display Test
APPID := RSM000001
CONTENTID := UP0001-$(APPID)_00-0000000000000000
ICON0 := ../native/ICON0.PNG

CFLAGS += -O2 -Wall -std=gnu99 -mcpu=cell $(MACHDEP) $(LIBPSL1GHT_INC)
LDFLAGS += $(MACHDEP)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT := $(CURDIR)/$(TARGET)
export VPATH := $(CURDIR)
export BUILDDIR := $(CURDIR)/$(BUILD)
export DEPSDIR := $(BUILDDIR)
CFILES := $(notdir $(wildcard *.c))
ifeq ($(strip $(CFILES)),)
$(error No C source files found)
endif
export LD := $(CC)
export OFILES := $(CFILES:.c=.o)
export INCLUDES := $(LIBPSL1GHT_INC) -I$(CURDIR)/$(BUILD)
.PHONY: $(BUILD) clean pkg
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	@rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT)*.pkg
pkg: $(BUILD) $(OUTPUT).pkg
else
DEPENDS := $(OFILES:.o=.d)
$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)
$(OFILES): 
-include $(DEPENDS)
endif
