# make            builds sensor.elf
# make DEFS="-DDEVICE_ID=8 -DREADINGS=0" OUT=sensor8.elf
CC := arm-none-eabi-gcc
OUT ?= sensor.elf
DEFS ?=
CFLAGS := -mcpu=cortex-m3 -mthumb -std=c11 -Os -g -ffreestanding -Wall -Wextra -Werror
LDFLAGS := -nostartfiles --specs=nano.specs -T mps2_an385.ld

.PHONY: all clean FORCE
all: $(OUT)
# FORCE: always rebuild, because DEFS can change without any file changing.
$(OUT): main.c startup.c telemetry.c telemetry.h mps2_an385.ld FORCE
	$(CC) $(CFLAGS) $(DEFS) $(LDFLAGS) main.c startup.c telemetry.c -o $@
	arm-none-eabi-size $@
clean:
	rm -f *.elf
