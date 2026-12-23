# PiKernel

A tiny bare-metal 64-bit kernel for the Raspberry Pi 5, 4 and 3. One
`kernel8.img` (about 17 KB) works on all three: it identifies the board from
the CPU type at boot.

![PiKernel on an emulated Pi 4](screenshot.png)

## What it does

- Boots from the Pi firmware, drops from EL2 to EL1, and relocates itself if
  the firmware loaded it at an unexpected address.
- Turns on the MMU and caches with identity-mapped page tables.
- Prints to an HDMI text console (firmware framebuffer) and to the serial port.
- Takes a 100 Hz timer interrupt (GICv2 on the Pi 4/5, the local interrupt
  controller on the Pi 3).
- Runs preemptive round-robin kernel threads with sleep.
- Catches CPU faults: a faulting thread is reported and killed, the kernel
  carries on.
- Has a small shell on the serial port: `help`, `info`, `ps`, `uptime`,
  `spawn`, `crash`, `clear`, `reboot`.

Not there (yet): user mode and system calls, a memory allocator, a file
system, more than one core, and USB (so no USB keyboard: input is serial only).

## Test status

| Board | Status |
|-------|--------|
| Pi 4  | Boots in QEMU (`raspi4b`): console, timer, tasks, fault recovery, shell all checked |
| Pi 3  | Same, in QEMU (`raspi3b`) |
| Pi 5  | Boots on real hardware: board detection, HDMI console, timer tick and tasks seen working. A display fix for its 16-bit native-resolution screen is in but not yet seen on the Pi. Serial shell, `reboot` and fault recovery not yet tried |

## Build

On an ARM64 Linux machine, `make`. From the Mac, this builds inside the
Multipass VM `remarkable-wolverine` and copies `kernel8.img` back:

```bash
./build-in-vm.sh
```

## Run in the emulator

Inside the VM (Ctrl-A then X quits):

```bash
make -C ~/pi-kernel qemu
```

## Run on a real Pi

1. Take a spare SD card with a FAT32 partition (do not use the EricOS card
   unless you are happy to replace its `config.txt`).
2. Copy `kernel8.img` and `sdcard/config.txt` to that partition.
3. Pi 3 and Pi 4 only: also copy the firmware files `bootcode.bin` (Pi 3),
   `start.elf`/`fixup.dat` (Pi 3) or `start4.elf`/`fixup4.dat` (Pi 4) from any
   Raspberry Pi OS boot partition. The Pi 5 keeps its firmware on the board.
4. Plug in HDMI and power on. The banner and a status bar with a running
   clock should appear within a couple of seconds.

If a Pi 5 shows a firmware error screen instead, copy `bcm2712-rpi-5-b.dtb`
from the EricOS boot partition onto the card as well.

### Serial console (needed to type commands)

115200 baud, 8N1.

- **Pi 5:** the 3-pin debug connector between the two HDMI ports (Raspberry Pi
  Debug Probe or a JST-SH serial cable). The GPIO header UART is not used.
  With a Debug Probe: plug the 3-pin cable into the probe's **U** (UART) port
  and the Pi's connector, plug the probe's USB into the Mac, then run
  `screen /dev/cu.usbmodem* 115200` (quit with Ctrl-A, K, Y).
- **Pi 3 / Pi 4:** GPIO 14 (TX, pin 8), GPIO 15 (RX, pin 10) and ground
  (pin 6), with a 3.3 V USB serial adapter.

## Files

| File | Contents |
|------|----------|
| `boot.S` | Entry point, exception-level drop, context switch |
| `vectors.S` | Exception vector table, register save/restore |
| `main.c` | Boot sequence, status bar task |
| `board.c` | Board detection, UART, firmware mailbox, reboot |
| `fb.c`, `font.h` | HDMI text console |
| `mmu.c` | Page tables |
| `irq.c` | Interrupt controller, timer tick, fault reports |
| `sched.c` | Tasks and the scheduler |
| `shell.c` | Serial shell |
| `lib.c` | `kprintf`, string and memory helpers |
