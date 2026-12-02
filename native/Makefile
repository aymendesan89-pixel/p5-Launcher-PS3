# Preliminary PSL1GHT build template.
# Requires a working PS3DEV/PSL1GHT toolchain in the build environment.
# Build output has not yet been verified.

TARGET := launcher
OBJS := main.o

include $(PSL1GHT)/ppu_rules

$(TARGET).elf: $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LIBS)

clean:
	rm -f $(OBJS) $(TARGET).elf $(TARGET).self $(TARGET).pkg

.PHONY: clean