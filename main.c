#include "kernel.h"

u64 boot_dtb;
extern char vectors[];

/* Keeps the bar at the top of the screen current, as visible proof that the
 * timer interrupt and the scheduler are alive. */
static void status_task(void *arg)
{
    (void)arg;
    char buf[160];

    for (;;) {
        u64 s = uptime_ms() / 1000;
        int ntasks = 0;
        for (int i = 0; i < NTASK; i++)
            if (tasks[i].state == T_RUNNABLE || tasks[i].state == T_SLEEPING)
                ntasks++;
        ksnprintf(buf, sizeof(buf), " %s %s | %s | up %02lu:%02lu:%02lu | %d tasks | tick %lu",
                  KERNEL_NAME, KERNEL_VERSION, board.name,
                  s / 3600, (s / 60) % 60, s % 60, ntasks, ticks);
        fb_status(buf);
        task_sleep(HZ / 2);
    }
}

void kmain(u64 dtb)
{
    boot_dtb = dtb;
    write_sysreg(vbar_el1, (u64)vectors);

    board_init();
    uart_init();
    kputs("\n[boot] serial console up\n");

    /* Firmware calls must happen while the caches are still off. */
    board_query();
    int have_fb = fb_init(1280, 720);
    kprintf("[boot] %s, framebuffer %s\n", board.name, have_fb ? "ok" : "not available");

    mmu_init();
    kputs("[boot] MMU and caches on\n");
    fb_enable();

    irq_init();
    sched_init();
    task_create("status", status_task, 0);
    irq_enable();

    kprintf("\n%s %s - a tiny kernel for the Raspberry Pi\n\n", KERNEL_NAME, KERNEL_VERSION);
    cmd_info();
    kputs("\nType 'help' on the serial console for commands.\n\n");

    shell();
}
