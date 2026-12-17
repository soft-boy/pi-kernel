#include "kernel.h"

/* Identity-mapped page tables, so the kernel can run with caches on.
 * The first 4 GB are mapped with 2 MB blocks as cached RAM, then the
 * ranges holding devices and the framebuffer are re-marked. */

#define PT_BLOCK   1UL
#define PT_TABLE   3UL
#define PT_AF      (1UL << 10)
#define PT_SH      (3UL << 8)
#define PT_ATTR(n) ((u64)(n) << 2)
#define PT_NX      ((1UL << 54) | (1UL << 53))

#define MAP_RAM     (PT_BLOCK | PT_AF | PT_SH | PT_ATTR(0))
#define MAP_DEVICE  (PT_BLOCK | PT_AF | PT_ATTR(1) | PT_NX)
#define MAP_NOCACHE (PT_BLOCK | PT_AF | PT_SH | PT_ATTR(2) | PT_NX)

#define MB2 (1UL << 21)
#define GB  (1UL << 30)

static u64 l0[512]    __attribute__((aligned(4096)));
static u64 l1[512]    __attribute__((aligned(4096)));
static u64 l2[4][512] __attribute__((aligned(4096)));

static void remap(u64 start, u64 end, u64 attr)
{
    for (u64 a = start & ~(MB2 - 1); a < end && a < 4 * GB; a += MB2)
        l2[a >> 30][(a >> 21) & 511] = a | attr;
}

void mmu_init(void)
{
    for (u64 g = 0; g < 4; g++) {
        for (u64 i = 0; i < 512; i++)
            l2[g][i] = (g << 30) | (i << 21) | MAP_RAM;
        l1[g] = (u64)l2[g] | PT_TABLE;
    }
    l0[0] = (u64)l1 | PT_TABLE;

    switch (board.id) {
    case 3:
        remap(0x3f000000, 0x40000000 + MB2, MAP_DEVICE);    /* peripherals + local intc */
        break;
    case 4:
        remap(0xfc000000, 4 * GB, MAP_DEVICE);
        break;
    case 5:
        l1[65] = (65 * GB) | MAP_DEVICE;    /* 0x10_4000_0000..0x10_7fff_ffff */
        break;
    }
    if (fb_addr)
        remap(fb_addr, fb_addr + fb_bytes, MAP_NOCACHE);

    /* attr0 = cached RAM, attr1 = device, attr2 = uncached RAM */
    write_sysreg(mair_el1, 0xffUL | (0x04UL << 8) | (0x44UL << 16));

    u64 ips = read_sysreg(id_aa64mmfr0_el1) & 7;
    if (ips > 5)
        ips = 5;
    write_sysreg(tcr_el1,
                 16UL |             /* 48-bit addresses through TTBR0 */
                 (1UL << 8) |       /* cacheable table walks */
                 (1UL << 10) |
                 (3UL << 12) |
                 (1UL << 23) |      /* nothing mapped through TTBR1 */
                 (ips << 32));
    write_sysreg(ttbr0_el1, (u64)l0);
    asm volatile("isb");
    asm volatile("tlbi vmalle1");
    asm volatile("dsb sy");
    asm volatile("isb");

    u64 sctlr = read_sysreg(sctlr_el1);
    sctlr |= (1UL << 0) | (1UL << 2) | (1UL << 12);     /* MMU, D-cache, I-cache */
    write_sysreg(sctlr_el1, sctlr);
    asm volatile("isb");
}
