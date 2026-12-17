#include "kernel.h"

/* Round-robin scheduler for kernel threads, preempted by the timer tick.
 * Task 0 is the boot thread (the shell), task 1 is the idle loop. */

#define IDLE 1

struct task tasks[NTASK];
struct task *current = &tasks[0];
volatile int need_resched;

static u8 stacks[NTASK][TASK_STACK] __attribute__((aligned(16)));

static void idle(void *arg)
{
    (void)arg;
    for (;;)
        asm volatile("wfi");
}

void sched_init(void)
{
    tasks[0].state = T_RUNNABLE;
    tasks[0].name = "shell";
    task_create("idle", idle, 0);
}

int task_create(const char *name, void (*fn)(void *), void *arg)
{
    u64 f = irq_save();
    int id = -1;

    for (int i = 1; i < NTASK; i++) {
        if (tasks[i].state == T_UNUSED || tasks[i].state == T_DEAD) {
            id = i;
            break;
        }
    }
    if (id >= 0) {
        struct task *t = &tasks[id];
        memset(t, 0, sizeof(*t));
        t->ctx[0]  = (u64)fn;                           /* x19 */
        t->ctx[1]  = (u64)arg;                          /* x20 */
        t->ctx[11] = (u64)task_tramp;                   /* x30 */
        t->ctx[12] = (u64)(stacks[id] + TASK_STACK);    /* sp */
        t->name = name;
        t->state = T_RUNNABLE;
    }
    irq_restore(f);
    return id;
}

void schedule(void)
{
    u64 f = irq_save();
    u64 now = ticks;
    int cur = (int)(current - tasks);
    int next = IDLE;

    need_resched = 0;
    for (int i = 0; i < NTASK; i++)
        if (tasks[i].state == T_SLEEPING && now >= tasks[i].wake)
            tasks[i].state = T_RUNNABLE;

    for (int k = 1; k <= NTASK; k++) {
        int i = (cur + k) % NTASK;
        if (i != IDLE && tasks[i].state == T_RUNNABLE) {
            next = i;
            break;
        }
    }

    if (next != cur) {
        struct task *prev = current;
        current = &tasks[next];
        cpu_switch(prev->ctx, current->ctx);
    }
    irq_restore(f);
}

void task_sleep(u64 nticks)
{
    u64 f = irq_save();
    current->wake = ticks + nticks;
    current->state = T_SLEEPING;
    schedule();
    irq_restore(f);
}

void task_exit(void)
{
    irq_save();
    current->state = T_DEAD;
    schedule();
    for (;;)
        ;
}
