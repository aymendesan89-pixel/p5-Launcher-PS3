.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "PSL1GHT must be set in the environment.")
endif
ifeq ($(strip $(RSXKIT_DIR)),)
$(error "RSXKIT_DIR must point to the built rsxkit source directory.")
endif

include $(PSL1GHT)/ppu_rules

TARGET := p5-rsxkit-launcher
BUILD := build
SOURCE := .
INCLUDE := $(RSXKIT_DIR)/include
DATA :=
PKGFILES := pkgfiles
LIBS := $(RSXKIT_DIR)/build/librsxkit.a -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lnet -lsysmodule -lfontFT -lfont -lrsx -lgcm_sys -lsysutil -lio -llv2 -lrt -lm
LIBPATHS += $(LIBPSL1GHT_LIB) -L$(PS3DEV)/portlibs/ppu/lib

TITLE := PS5 Style Launcher RSX
APPID := P5L000002
CONTENTID := UP0001-$(APPID)_00-0000000000000000

CFLAGS += -O2 -Wall -std=gnu99 -mcpu=cell $(MACHDEP) $(LIBPSL1GHT_INC) -I$(RSXKIT_DIR)/include -I$(PS3DEV)/portlibs/ppu/include
LDFLAGS += $(MACHDEP)
CXXFLAGS += -O2 -Wall -mcpu=cell $(MACHDEP)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT := $(CURDIR)/$(TARGET)
export VPATH := $(foreach dir,$(SOURCE),$(CURDIR)/$(dir)) $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export BUILDDIR := $(CURDIR)/$(BUILD)
export DEPSDIR := $(BUILDDIR)

CFILES := $(foreach dir,$(SOURCE),$(notdir $(wildcard $(dir)/*.c)))
CXXFILES := $(foreach dir,$(SOURCE),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES := $(foreach dir,$(SOURCE),$(notdir $(wildcard $(dir)/*.S)))
BINFILES := $(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.bin)))
VCGFILES := $(foreach dir,$(SOURCE),$(notdir $(wildcard $(dir)/*.vcg)))

ifeq ($(strip $(CXXFILES)),)
export LD := $(CC)
else
export LD := $(CXX)
endif

export OFILES := $(CFILES:.c=.o) $(CXXFILES:.cpp=.o) $(SFILES:.S=.o) $(VCGFILES:.vcg=.vcg.o) $(BINFILES:.bin=.bin.o)
export BINFILES := $(BINFILES:.bin=.bin.h)
export INCLUDES := $(LIBPSL1GHT_INC) $(foreach dir,$(INCLUDE),-I$(CURDIR)/$(dir)) -I$(CURDIR)/$(BUILD)

.PHONY: $(BUILD) clean pkg
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo "[RM] $(notdir $(OUTPUT))"
	@rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).a $(OUTPUT)*.pkg

pkg: $(BUILD) $(OUTPUT).pkg

else
DEPENDS := $(OFILES:.o=.d)
$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)
$(OFILES): $(BINFILES)
-include $(DEPENDS)
endif
