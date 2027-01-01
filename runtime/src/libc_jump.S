// Our own setjmp and longjmp: main reserves 312 bytes, and the version of bionic adds a
// checksum and the signal mask, which are not needed here. Lua uses them in every
// protected call.
//
// The trampolines jump without touching x30, so here it is the return to the game. x18 is
// not saved: for the game it is a temporary.
    .text

    .globl hle_setjmp
    .type hle_setjmp, %function
hle_setjmp:
    mov x9, sp
    stp x19, x20, [x0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    str x9, [x0, #96]
    stp d8, d9, [x0, #112]
    stp d10, d11, [x0, #128]
    stp d12, d13, [x0, #144]
    stp d14, d15, [x0, #160]
    mov w0, #0
    ret
    .size hle_setjmp, . - hle_setjmp

    .globl hle_longjmp
    .type hle_longjmp, %function
hle_longjmp:
    ldp x19, x20, [x0]
    ldp x21, x22, [x0, #16]
    ldp x23, x24, [x0, #32]
    ldp x25, x26, [x0, #48]
    ldp x27, x28, [x0, #64]
    ldp x29, x30, [x0, #80]
    ldr x9, [x0, #96]
    ldp d8, d9, [x0, #112]
    ldp d10, d11, [x0, #128]
    ldp d12, d13, [x0, #144]
    ldp d14, d15, [x0, #160]
    mov sp, x9
    cmp w1, #0
    csinc w0, w1, wzr, ne
    ret
    .size hle_longjmp, . - hle_longjmp

    .section .note.GNU-stack, "", %progbits
