// Entry point. The Pi firmware loads kernel8.img and jumps here on core 0
// with x0 = device tree pointer, MMU off, normally in EL2.

.section ".text.boot", "ax"
.globl _start
_start:
    mov     x20, x0                 // keep the device tree pointer

    // Only core 0 runs the kernel; park any other core.
    mrs     x1, mpidr_el1
    tst     x1, #0xffffff
    b.ne    park

    // If the firmware loaded us somewhere other than the link address,
    // copy the image to where it was linked and restart there.
    adr     x1, _start
    ldr     x2, =_start
    cmp     x1, x2
    b.eq    in_place
    ldr     x3, =_edata
    sub     x3, x3, x2
    mov     x4, x2
1:  ldrb    w5, [x1], #1
    strb    w5, [x4], #1
    subs    x3, x3, #1
    b.ne    1b
    ic      iallu
    isb
    mov     x0, x20
    br      x2

in_place:
    mrs     x1, CurrentEL
    lsr     x1, x1, #2
    cmp     x1, #3
    b.ne    not_el3

    // EL3 -> EL2 (only seen under some emulators)
    mov     x2, #0x5b1              // NS | RES1 | SMD | HCE | RW
    msr     scr_el3, x2
    mov     x2, #0x3c9              // EL2h, interrupts masked
    msr     spsr_el3, x2
    adr     x2, from_el2
    msr     elr_el3, x2
    eret

not_el3:
    cmp     x1, #1
    b.eq    in_el1

from_el2:
    // EL2 -> EL1
    mov     x2, #3                  // let EL1 use the timers/counters
    msr     cnthctl_el2, x2
    msr     cntvoff_el2, xzr
    mov     x2, #(1 << 31)          // EL1 is AArch64
    msr     hcr_el2, x2
    mov     x2, #0x33ff             // no FP/SIMD traps to EL2
    msr     cptr_el2, x2
    ldr     x2, =0x30d00800         // SCTLR_EL1 reset value: MMU and caches off
    msr     sctlr_el1, x2
    mov     x2, #0x3c5              // EL1h, interrupts masked
    msr     spsr_el2, x2
    adr     x2, in_el1
    msr     elr_el2, x2
    eret

in_el1:
    mov     x2, #(3 << 20)          // FP/SIMD allowed (the kernel itself uses none)
    msr     cpacr_el1, x2
    isb

    ldr     x1, =boot_stack_top
    mov     sp, x1

    ldr     x1, =__bss_start
    ldr     x2, =__bss_end
2:  cmp     x1, x2
    b.hs    3f
    str     xzr, [x1], #8
    b       2b
3:
    mov     x0, x20
    bl      kmain

park:
    wfe
    b       park

.ltorg

// void cpu_switch(u64 *prev_ctx, u64 *next_ctx)
// Saves the callee-saved registers of the running task and loads the next one's.
.globl cpu_switch
cpu_switch:
    mov     x9, sp
    stp     x19, x20, [x0, #0]
    stp     x21, x22, [x0, #16]
    stp     x23, x24, [x0, #32]
    stp     x25, x26, [x0, #48]
    stp     x27, x28, [x0, #64]
    stp     x29, x30, [x0, #80]
    str     x9,       [x0, #96]
    ldp     x19, x20, [x1, #0]
    ldp     x21, x22, [x1, #16]
    ldp     x23, x24, [x1, #32]
    ldp     x25, x26, [x1, #48]
    ldp     x27, x28, [x1, #64]
    ldp     x29, x30, [x1, #80]
    ldr     x9,       [x1, #96]
    mov     sp, x9
    ret

// First code a new task runs: x19 = function, x20 = argument.
.globl task_tramp
task_tramp:
    msr     daifclr, #2
    mov     x0, x20
    blr     x19
    bl      task_exit
    b       park

.section ".bss"
.balign 16
boot_stack:
    .space  16384
boot_stack_top:
