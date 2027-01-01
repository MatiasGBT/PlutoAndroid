// Crossings between Android and the game. See recomp_abi.h.
#define TP_SLOT 16  // TLS_SLOT_APP of bionic, reserved for applications

    .text

    .globl recomp_thread_attach
    .type recomp_thread_attach, %function
recomp_thread_attach:
    str x18, [x0]
    mrs x9, tpidr_el0
    str x0, [x9, #TP_SLOT]
    ret
    .size recomp_thread_attach, . - recomp_thread_attach

    .globl recomp_thread_detach
    .type recomp_thread_detach, %function
recomp_thread_detach:
    mrs x9, tpidr_el0
    str xzr, [x9, #TP_SLOT]
    ret
    .size recomp_thread_detach, . - recomp_thread_detach

    .globl recomp_call
    .type recomp_call, %function
recomp_call:
    .cfi_startproc
    stp x29, x30, [sp, #-32]!
    .cfi_def_cfa_offset 32
    .cfi_offset x29, -32
    .cfi_offset x30, -24
    mov x29, sp
    str x18, [sp, #16]
    mov x16, x0
    mov x0, x1
    mov x1, x2
    mov x2, x3
    mov x3, x4
    mov x4, x5
    mov x5, x6
    mov x6, x7
    blr x16
    ldr x18, [sp, #16]
    ldp x29, x30, [sp], #32
    .cfi_def_cfa_offset 0
    .cfi_restore x29
    .cfi_restore x30
    ret
    .cfi_endproc
    .size recomp_call, . - recomp_call

    .section .note.GNU-stack, "", %progbits
