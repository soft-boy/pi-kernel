#pragma once

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long      u64;
typedef long               s64;
typedef __builtin_va_list  va_list;
#define va_start __builtin_va_start
#define va_end   __builtin_va_end
#define va_arg   __builtin_va_arg

#define KERNEL_NAME    "PiKernel"
#define KERNEL_VERSION "0.1"
#define HZ             100          /* timer ticks per second */

/* ---- CPU helpers ---- */
#define read_sysreg(r)                              \
    ({                                              \
        u64 _v;                                     \
        asm volatile("mrs %0, " #r : "=r"(_v));     \
        _v;                                         \
    })

#define write_sysreg(r, v)                          \
    do {                                            \
        u64 _v = (u64)(v);                          \
        asm volatile("msr " #r ", %0" : : "r"(_v)); \
    } while (0)

static inline u32 mmio_read(u64 a)
{
    return *(volatile u32 *)a;
}

static inline void mmio_write(u64 a, u32 v)
{
    *(volatile u32 *)a = v;
}

static inline u64 irq_save(void)
{
    u64 f = read_sysreg(daif);
    asm volatile("msr daifset, #2");
    return f;
}

static inline void irq_restore(u64 f)
{
    write_sysreg(daif, f);
}

static inline void irq_enable(void)
{
    asm volatile("msr daifclr, #2");
}

/* ---- board.c: which Pi we are on, UART, mailbox, power ---- */
struct board {
    int         id;         /* 3, 4 or 5 */
    const char *name;
    u64 uart;               /* PL011 */
    u64 gpio;               /* 0 if the UART pins need no setup */
    u64 mbox;               /* VideoCore mailbox */
    u64 pm;                 /* power management / watchdog */
    u64 gicd, gicc;         /* GICv2, or 0 on the Pi 3 */
    u64 local;              /* Pi 3 per-core interrupt controller */
    u32 uart_clock;
    u32 revision;           /* from the firmware */
    u64 ram_base, ram_size;
};
extern struct board board;

void board_init(void);
void board_query(void);
void uart_init(void);
void uart_putc(char c);
int  uart_getc(void);       /* -1 if nothing is waiting */
int  mbox_call(u32 *buf);   /* only valid before the MMU is on */
extern u32 mbox_buf[36];
void reboot(void);

/* ---- fb.c: HDMI text console ---- */
int  fb_init(u32 width, u32 height);
void fb_enable(void);
void fb_putc(char c);
void fb_status(const char *s);
void fb_clear(void);
extern u64 fb_addr, fb_bytes;
extern u32 fb_width, fb_height, fb_depth;

/* ---- mmu.c ---- */
void mmu_init(void);

/* ---- irq.c ---- */
extern volatile u64 ticks;
void irq_init(void);
u64  uptime_ms(void);
void irq_handler(void);
void fault_handler(u64 kind, u64 *frame);

/* ---- sched.c ---- */
#define NTASK      8
#define TASK_STACK 16384
enum { T_UNUSED, T_RUNNABLE, T_SLEEPING, T_DEAD };
struct task {
    u64         ctx[13];    /* x19..x30, sp: see cpu_switch */
    int         state;
    u64         wake;
    u64         runticks;
    const char *name;
};
extern struct task tasks[NTASK];
extern struct task *current;
extern volatile int need_resched;

void sched_init(void);
int  task_create(const char *name, void (*fn)(void *), void *arg);
void task_exit(void);
void task_sleep(u64 nticks);
void schedule(void);
void cpu_switch(u64 *prev, u64 *next);
void task_tramp(void);

/* ---- lib.c ---- */
void *memset(void *d, int c, u64 n);
void *memcpy(void *d, const void *s, u64 n);
int   strcmp(const char *a, const char *b);
void  kprintf(const char *fmt, ...);
int   ksnprintf(char *buf, u64 size, const char *fmt, ...);
void  kputs(const char *s);
void  panic(const char *msg);

/* ---- shell.c ---- */
void shell(void);
void cmd_info(void);

extern char _start[], _edata[], _end[];
extern u64 boot_dtb;
