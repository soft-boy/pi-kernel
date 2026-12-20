#include "kernel.h"

struct board board;

/* The CPU core type tells us which Pi this is, and so where its devices live. */
void board_init(void)
{
    u32 part = (read_sysreg(midr_el1) >> 4) & 0xfff;

    if (part == 0xd0b) {                    /* Cortex-A76: Pi 5 */
        board.id   = 5;
        board.name = "Raspberry Pi 5";
        board.uart = 0x107d001000;          /* debug UART (3-pin connector) */
        board.gpio = 0;
        board.mbox = 0x107c013880;
        board.pm   = 0x107d200000;
        board.gicd = 0x107fff9000;
        board.gicc = 0x107fffa000;
        board.uart_clock = 9216000;
    } else if (part == 0xd08) {             /* Cortex-A72: Pi 4 */
        board.id   = 4;
        board.name = "Raspberry Pi 4";
        board.uart = 0xfe201000;
        board.gpio = 0xfe200000;
        board.mbox = 0xfe00b880;
        board.pm   = 0xfe100000;
        board.gicd = 0xff841000;
        board.gicc = 0xff842000;
        board.uart_clock = 48000000;
    } else {                                /* Cortex-A53: Pi 3 */
        board.id   = 3;
        board.name = "Raspberry Pi 3";
        board.uart = 0x3f201000;
        board.gpio = 0x3f200000;
        board.mbox = 0x3f00b880;
        board.pm   = 0x3f100000;
        board.local = 0x40000000;
        board.uart_clock = 48000000;
    }
}

/* ---- PL011 UART ---- */
#define UART_DR    0x00
#define UART_FR    0x18
#define UART_IBRD  0x24
#define UART_FBRD  0x28
#define UART_LCRH  0x2c
#define UART_CR    0x30
#define UART_IMSC  0x38
#define UART_ICR   0x44
#define FR_RXFE    (1 << 4)
#define FR_TXFF    (1 << 5)
#define BAUD       115200

void uart_init(void)
{
    u64 u = board.uart;
    u32 cr = mmio_read(u + UART_CR);

    /* If the firmware already has the UART running (it does on the Pi 5, where
     * it prints its own boot log at 115200), keep its baud rate: the clock
     * feeding the UART is whatever the firmware set, not a fixed value we can
     * assume. Just make sure receive is on too. */
    if ((cr & 0x101) == 0x101) {
        mmio_write(u + UART_IMSC, 0);
        mmio_write(u + UART_CR, cr | 0x300);
        return;
    }

    mmio_write(u + UART_CR, 0);
    if (board.gpio) {                       /* GPIO 14/15 -> ALT0 (TXD0/RXD0) */
        u32 sel = mmio_read(board.gpio + 0x04);
        sel &= ~((7 << 12) | (7 << 15));
        sel |= (4 << 12) | (4 << 15);
        mmio_write(board.gpio + 0x04, sel);
    }
    mmio_write(u + UART_ICR, 0x7ff);
    u32 div = (board.uart_clock * 4) / BAUD;    /* divisor in 1/64ths */
    mmio_write(u + UART_IBRD, div >> 6);
    mmio_write(u + UART_FBRD, div & 0x3f);
    mmio_write(u + UART_LCRH, 0x70);            /* 8N1, FIFOs on */
    mmio_write(u + UART_IMSC, 0);
    mmio_write(u + UART_CR, 0x301);             /* enable, TX, RX */
}

static void uart_tx(char c)
{
    /* Bounded wait, so a UART that is not there can never hang the kernel. */
    for (int i = 0; i < 1000000 && (mmio_read(board.uart + UART_FR) & FR_TXFF); i++)
        ;
    mmio_write(board.uart + UART_DR, (u8)c);
}

void uart_putc(char c)
{
    if (c == '\n')
        uart_tx('\r');
    uart_tx(c);
}

int uart_getc(void)
{
    if (mmio_read(board.uart + UART_FR) & FR_RXFE)
        return -1;
    return mmio_read(board.uart + UART_DR) & 0xff;
}

/* ---- VideoCore mailbox (property channel) ---- */
#define MBOX_READ    0x00
#define MBOX_STATUS  0x18
#define MBOX_WRITE   0x20
#define MBOX_FULL    0x80000000
#define MBOX_EMPTY   0x40000000
#define MBOX_CH_PROP 8

u32 mbox_buf[36] __attribute__((aligned(16)));

int mbox_call(u32 *buf)
{
    u32 msg = (u32)(u64)buf | MBOX_CH_PROP;
    int spin;

    for (spin = 0; mmio_read(board.mbox + MBOX_STATUS) & MBOX_FULL; spin++)
        if (spin > 5000000)
            return 0;
    mmio_write(board.mbox + MBOX_WRITE, msg);

    for (;;) {
        for (spin = 0; mmio_read(board.mbox + MBOX_STATUS) & MBOX_EMPTY; spin++)
            if (spin > 5000000)
                return 0;
        if (mmio_read(board.mbox + MBOX_READ) == msg)
            return buf[1] == 0x80000000;
    }
}

/* Ask the firmware for the board revision and how much RAM the ARM side has. */
void board_query(void)
{
    u32 *m = mbox_buf;

    m[0] = 7 * 4; m[1] = 0;
    m[2] = 0x10002; m[3] = 4; m[4] = 0; m[5] = 0;       /* get board revision */
    m[6] = 0;
    if (mbox_call(m))
        board.revision = m[5];

    m[0] = 8 * 4; m[1] = 0;
    m[2] = 0x10005; m[3] = 8; m[4] = 0; m[5] = 0; m[6] = 0;   /* get ARM memory */
    m[7] = 0;
    if (mbox_call(m)) {
        board.ram_base = m[5];
        board.ram_size = m[6];
    }
}

/* ---- reset through the watchdog ---- */
void reboot(void)
{
    const u32 pass = 0x5a000000;

    irq_save();
    mmio_write(board.pm + 0x24, pass | 10);     /* PM_WDOG: a few ticks */
    mmio_write(board.pm + 0x1c, pass | 0x20);   /* PM_RSTC: full reset */
    for (;;)
        asm volatile("wfi");
}
