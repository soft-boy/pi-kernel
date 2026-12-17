# Builds kernel8.img. On an ARM64 Linux machine the native gcc works as is;
# elsewhere set CROSS (for example CROSS=aarch64-elf- or aarch64-linux-gnu-).
ifneq ($(shell uname -m),aarch64)
CROSS ?= aarch64-elf-
endif

CC      = $(CROSS)gcc
LD      = $(CROSS)ld
OBJCOPY = $(CROSS)objcopy

CFLAGS = -O2 -Wall -Wextra -ffreestanding -nostdlib -nostdinc \
         -mgeneral-regs-only -mstrict-align -fno-pic -fno-pie \
         -fno-stack-protector -fno-asynchronous-unwind-tables \
         -fno-tree-loop-distribute-patterns $(EXTRA)

OBJS = build/boot.o build/vectors.o build/main.o build/board.o build/fb.o \
       build/mmu.o build/irq.o build/sched.o build/lib.o build/shell.o

all: kernel8.img

kernel8.img: build/kernel.elf
	$(OBJCOPY) -O binary $< $@

build/kernel.elf: $(OBJS) linker.ld
	$(LD) -nostdlib -static --build-id=none -T linker.ld -o $@ $(OBJS)

build/%.o: %.c kernel.h font.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: %.S | build
	$(CC) $(CFLAGS) -c $< -o $@

build:
	mkdir -p build

# Boot it in an emulator (the serial console is this terminal; Ctrl-A X quits).
qemu: kernel8.img
	qemu-system-aarch64 -M raspi4b -kernel kernel8.img -serial mon:stdio

clean:
	rm -rf build kernel8.img

.PHONY: all qemu clean
