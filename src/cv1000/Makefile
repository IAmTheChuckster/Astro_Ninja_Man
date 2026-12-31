# Needs gcc-sh-elf and binutils-sh-elf (Ubuntu packages).
OUT ?= ../../work/build
CC = sh-elf-gcc
CFLAGS = -DNES_BLITTER -DNES_SOUND -DNES_ALL_SPRITES -DNES_STARS -m3 -mb -O2 -std=gnu11 -Wall -Wextra -Wno-unused-value -Wno-missing-field-initializers -Wno-implicit-fallthrough -ffreestanding -fno-builtin -nostdlib -fno-strict-aliasing
SRC = crt0.S main.c hw.c testscreen.c game.c sound.c ../nes/nes.c ../nes/mods.c
$(OUT)/program.bin: $(SRC) hw.h cv1000.h ../nes/nes.h ../nes/palette.h ../nes/stars.h ../sound/sounds.h link.ld Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -T link.ld -Wl,-Map,$(OUT)/program.map -o $(OUT)/program.elf $(SRC) -lgcc
	sh-elf-objcopy -O binary $(OUT)/program.elf $@
	sh-elf-size $(OUT)/program.elf
