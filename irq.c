#include "kernel.h"

/* Interrupt controller, the periodic timer tick, and fault reporting. */

#define GICD_CTLR        0x000
#define GICD_ISENABLER0  0x100
#define GICD_IPRIORITYR  0x400
#define GICC_CTLR        0x000
#define GICC_PMR         0x004
#define GICC_IAR         0x00c
#define GICC_EOIR        0x010
#define IRQ_VTIMER       27         /* virtual timer PPI */

#define LOCAL_TIMER_INT_CTRL0 0x40
#define LOCAL_IRQ_SOURCE0     0x60
#define LOCAL_CNTV            (1 << 3)

volatile u64 ticks;
static u64 timer_interval, timer_next, timer_freq, timer_boot;

void irq_init(void)
{
    if (board.gicd) {
        mmio_write(board.gicd + GICD_CTLR, 0);
        *(volatile u8 *)(board.gicd + GICD_IPRIORITYR + IRQ_VTIMER) = 0x80;
        mmio_write(board.gicd + GICD_ISENABLER0, 1u << IRQ_VTIMER);
        mmio_write(board.gicd + GICD_CTLR, 3);
        mmio_write(board.gicc + GICC_PMR, 0xff);
        mmio_write(board.gicc + GICC_CTLR, 7);
    } else {
        mmio_write(board.local + LOCAL_TIMER_INT_CTRL0, LOCAL_CNTV);
    }

    u64 freq = read_sysreg(cntfrq_el0);
    if (freq == 0)
        freq = 54000000;
    timer_freq = freq;
    timer_interval = freq / HZ;
    timer_boot = read_sysreg(cntvct_el0);
    timer_next = timer_boot + timer_interval;
    write_sysreg(cntv_cval_el0, timer_next);
    write_sysreg(cntv_ctl_el0, 1);
}

/* Wall-clock time since boot, read straight from the hardware counter. */
u64 uptime_ms(void)
{
    if (!timer_freq)
        return 0;
    return (read_sysreg(cntvct_el0) - timer_boot) / (timer_freq / 1000);
}

static void timer_tick(void)
{
    u64 now = read_sysreg(cntvct_el0);

    timer_next += timer_interval;
    if (timer_next <= now)                  /* fell behind: do not replay the backlog */
        timer_next = now + timer_interval;
    write_sysreg(cntv_cval_el0, timer_next);

    ticks++;
    current->runticks++;
    need_resched = 1;
}

/* Called from vectors.S with interrupts masked, on the interrupted task's stack. */
void irq_handler(void)
{
    if (board.gicd) {
        u32 iar = mmio_read(board.gicc + GICC_IAR);
        u32 id = iar & 0x3ff;
        if (id == IRQ_VTIMER)
            timer_tick();
        if (id < 1020)
            mmio_write(board.gicc + GICC_EOIR, iar);
    } else {
        if (mmio_read(board.local + LOCAL_IRQ_SOURCE0) & LOCAL_CNTV)
            timer_tick();
    }

    if (need_resched)
        schedule();
}

static const char *const fault_kind[] = {
    "synchronous exception", "unexpected synchronous exception",
    "unexpected IRQ", "FIQ", "SError",
};

static const char *esr_class(u64 esr)
{
    switch (esr >> 26) {
    case 0x00: return "unknown instruction";
    case 0x07: return "FP/SIMD access";
    case 0x15: return "system call";
    case 0x21: return "instruction abort";
    case 0x22: return "PC alignment";
    case 0x25: return "data abort";
    case 0x26: return "SP alignment";
    case 0x3c: return "breakpoint";
    default:   return "other";
    }
}

/* frame: x0..x30, elr, spsr as saved by kernel_entry. */
void fault_handler(u64 kind, u64 *frame)
{
    u64 esr = read_sysreg(esr_el1);
    u64 far = read_sysreg(far_el1);
    int tid = (int)(current - tasks);

    kprintf("\n*** %s in task %d (%s)\n", fault_kind[kind], tid, current->name);
    kprintf("    cause %s (ESR %08lx)\n", esr_class(esr), esr);
    kprintf("    pc    %016lx   addr %016lx\n", frame[31], far);
    kprintf("    sp    %016lx   lr   %016lx\n", (u64)(frame + 34), frame[30]);

    /* A faulting worker task is killed; the kernel carries on. */
    if (kind == 0 && tid >= 2) {
        kprintf("    task killed, kernel continues\n");
        task_exit();
    }
    panic("unrecoverable fault");
}
