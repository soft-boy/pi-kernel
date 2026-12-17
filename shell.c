#include "kernel.h"

/* A small command shell on the serial port (output is mirrored on HDMI). */

static const char *const state_name[] = { "-", "ready", "sleep", "dead" };

static void print_uptime(void)
{
    u64 s = uptime_ms() / 1000;
    kprintf("up %02lu:%02lu:%02lu (%lu ticks at %d Hz)\n",
            s / 3600, (s / 60) % 60, s % 60, ticks, HZ);
}

void cmd_info(void)
{
    kprintf("board      %s (firmware revision %x)\n", board.name, board.revision);
    kprintf("cpu        MIDR %08lx, running at EL%lu\n",
            read_sysreg(midr_el1), read_sysreg(CurrentEL) >> 2);
    kprintf("memory     %lu MB at %p\n", board.ram_size >> 20, board.ram_base);
    kprintf("kernel     %p - %p (%lu KB image, %lu KB with bss)\n",
            (u64)_start, (u64)_end,
            (u64)(_edata - _start) >> 10, (u64)(_end - _start) >> 10);
    kprintf("timer      %lu Hz counter, %d Hz tick, %s\n", read_sysreg(cntfrq_el0), HZ,
            board.gicd ? "GICv2" : "BCM2836 local interrupt controller");
    if (fb_addr)
        kprintf("display    %ux%u, %u bits per pixel, framebuffer at %p\n",
                fb_width, fb_height, fb_depth, fb_addr);
    else
        kprintf("display    none (serial console only)\n");
    kprintf("devicetree %p\n", boot_dtb);
}

static void cmd_ps(void)
{
    kprintf("ID  NAME      STATE  CPU-TICKS\n");
    for (int i = 0; i < NTASK; i++) {
        struct task *t = &tasks[i];
        if (t->state == T_UNUSED)
            continue;
        kprintf("%2d  %8s  %5s  %lu%s\n", i, t->name, state_name[t->state],
                t->runticks, t == current ? "  <- running" : "");
    }
}

static void worker(void *arg)
{
    (void)arg;
    int id = (int)(current - tasks);
    for (int i = 1; i <= 5; i++) {
        kprintf("[worker %d] step %d of 5\n", id, i);
        task_sleep(HZ);
    }
    kprintf("[worker %d] done\n", id);
}

static void crasher(void *arg)
{
    (void)arg;
    *(volatile u64 *)0x8000000000 = 42;     /* nothing is mapped here */
}

static void run(const char *cmd)
{
    if (!*cmd)
        return;
    if (!strcmp(cmd, "help")) {
        kputs("help    this list\n"
              "info    board, CPU, memory and display details\n"
              "ps      list tasks\n"
              "uptime  time since boot\n"
              "spawn   start a background worker task\n"
              "crash   start a task that faults (the kernel survives)\n"
              "clear   clear the screen\n"
              "reboot  reset the Pi\n");
    } else if (!strcmp(cmd, "info")) {
        cmd_info();
    } else if (!strcmp(cmd, "ps")) {
        cmd_ps();
    } else if (!strcmp(cmd, "uptime")) {
        print_uptime();
    } else if (!strcmp(cmd, "spawn")) {
        if (task_create("worker", worker, 0) < 0)
            kputs("no free task slot\n");
    } else if (!strcmp(cmd, "crash")) {
        if (task_create("crasher", crasher, 0) < 0)
            kputs("no free task slot\n");
        else
            task_sleep(2);                  /* let it run before the next prompt */
    } else if (!strcmp(cmd, "clear")) {
        u64 f = irq_save();
        fb_clear();
        irq_restore(f);
        kputs("\x1b[2J\x1b[H");
    } else if (!strcmp(cmd, "reboot")) {
        kputs("rebooting...\n");
        reboot();
    } else {
        kprintf("unknown command '%s' (try 'help')\n", cmd);
    }
}

void shell(void)
{
    char line[80];
    int n = 0;

    kputs("> ");
    for (;;) {
        int c = uart_getc();
        if (c < 0) {
            task_sleep(1);
            continue;
        }
        if (c == '\r' || c == '\n') {
            kputs("\n");
            line[n] = 0;
            run(line);
            n = 0;
            kputs("> ");
        } else if (c == 0x7f || c == '\b') {
            if (n > 0) {
                n--;
                uart_putc('\b');
                uart_putc(' ');
                uart_putc('\b');
                u64 f = irq_save();
                fb_putc('\b');
                irq_restore(f);
            }
        } else if (c >= 32 && c < 127 && n < (int)sizeof(line) - 1) {
            line[n++] = (char)c;
            kprintf("%c", c);
        }
    }
}
