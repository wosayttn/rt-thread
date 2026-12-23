CROSS_COMPILE ?= arm-none-eabi-
CC            := $(CROSS_COMPILE)gcc
OBJCOPY       := $(CROSS_COMPILE)objcopy
SIZE          := $(CROSS_COMPILE)size

SDK_INC       ?= ../packages/nuvoton-series-latest/NUC980/Driver/Include
TARGET        := spinand_spl

CFLAGS        := -mcpu=arm926ej-s -Os -Wall -Wextra -Werror \
                 -ffreestanding -nostdlib -fno-builtin -fno-delete-null-pointer-checks \
                 -I$(SDK_INC)
LDFLAGS       := -T $(TARGET).ld -Wl,--gc-sections,--no-warn-rwx-segments

.PHONY: all clean

all: $(TARGET).bin

$(TARGET).elf: $(TARGET).c $(TARGET).ld
	$(CC) $(CFLAGS) $(LDFLAGS) $(TARGET).c -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -f $(TARGET).elf $(TARGET).bin
