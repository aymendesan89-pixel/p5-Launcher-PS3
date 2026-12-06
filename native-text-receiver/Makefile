.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "PSL1GHT must be set in the environment.")
endif
ifeq ($(strip $(RSXKIT_DIR)),)
$(error "RSXKIT_DIR must point to the built rsxkit source directory.")
endif

include $(PSL1GHT)/ppu_rules

TARGET := ps3-text-receiver
BUILD := build
SOURCE := .
INCLUDE := $(RSXKIT_DIR)/include
DATA :=
LIBS := $(RSXKIT_DIR)/build/librsxkit.a -lnet -lsysmodule -lfontFT -lfont -lrsx -lgcm_sys -lsysutil -lio -llv2 -lrt -lm
LIBPATHS += $(LIBPSL1GHT_LIB)

TITLE := PS3 Text Receiver
APPID := P5R000001
CONTENTID := UP0001-$(APPID)_00-0000000000000000

CFLAGS += -O2 -Wall -std=gnu99 -mcpu=cell $(MACHDEP) $(LIBPSL1GHT_INC) -I$(RSXKIT_DIR)/include
LDFLAGS += $(MACHDEP)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT := $(CURDIR)/$(TARGET)
export VPATH := $(CURDIR)
export BUILDDIR := $(CURDIR)/$(BUILD)
export DEPSDIR := $(BUILDDIR)
CFILES := $(notdir $(wildcard *.c))
CXXFILES :=
SFILES :=
BINFILES :=
VCGFILES :=
export LD := $(CC)
export OFILES := $(CFILES:.c=.o)
export INCLUDES := $(LIBPSL1GHT_INC) -I$(CURDIR)/$(INCLUDE) -I$(CURDIR)/$(BUILD)
.PHONY: $(BUILD) clean pkg
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).pkg $(OUTPUT).gnpdrm.pkg
pkg: $(BUILD) $(OUTPUT).pkg
else
DEPENDS := $(OFILES:.o=.d)
$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)
$(OFILES): $(BINFILES)
-include $(DEPENDS)
endif
