// EL1 exception vector table and register save/restore.

.macro kernel_entry
    sub     sp, sp, #272
    stp     x0, x1,   [sp, #0]
    stp     x2, x3,   [sp, #16]
    stp     x4, x5,   [sp, #32]
    stp     x6, x7,   [sp, #48]
    stp     x8, x9,   [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    mrs     x21, elr_el1
    mrs     x22, spsr_el1
    stp     x30, x21, [sp, #240]
    str     x22,      [sp, #256]
.endm

.macro kernel_exit
    ldr     x22,      [sp, #256]
    ldp     x30, x21, [sp, #240]
    msr     elr_el1, x21
    msr     spsr_el1, x22
    ldp     x0, x1,   [sp, #0]
    ldp     x2, x3,   [sp, #16]
    ldp     x4, x5,   [sp, #32]
    ldp     x6, x7,   [sp, #48]
    ldp     x8, x9,   [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x19, [sp, #144]
    ldp     x20, x21, [sp, #160]
    ldp     x22, x23, [sp, #176]
    ldp     x24, x25, [sp, #192]
    ldp     x26, x27, [sp, #208]
    ldp     x28, x29, [sp, #224]
    add     sp, sp, #272
    eret
.endm

.macro ventry label
.balign 128
    b       \label
.endm

.macro fault_stub name, kind
\name:
    kernel_entry
    mov     x0, #\kind
    mov     x1, sp
    bl      fault_handler
    kernel_exit
.endm

.section ".text"
.balign 2048
.globl vectors
vectors:
    ventry  bad_sync        // EL1t
    ventry  bad_irq
    ventry  bad_fiq
    ventry  bad_serror
    ventry  el1_sync        // EL1h: the kernel's own exceptions
    ventry  el1_irq
    ventry  bad_fiq
    ventry  bad_serror
    ventry  bad_sync        // EL0 64-bit (no user mode yet)
    ventry  bad_irq
    ventry  bad_fiq
    ventry  bad_serror
    ventry  bad_sync        // EL0 32-bit
    ventry  bad_irq
    ventry  bad_fiq
    ventry  bad_serror

el1_irq:
    kernel_entry
    bl      irq_handler
    kernel_exit

fault_stub el1_sync,   0
fault_stub bad_sync,   1
fault_stub bad_irq,    2
fault_stub bad_fiq,    3
fault_stub bad_serror, 4
