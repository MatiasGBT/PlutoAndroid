// Entries for the functions returned by vkGet*ProcAddr: see vulkan_thunk in vulkan.cpp.
#define TP_SLOT 16  // TLS_SLOT_APP, as in recomp_abi.S
#define COUNT 256   // as in vulkan.cpp

    .text
    .balign 8
    .hidden vulkan_thunks, vulkan_thunk_targets
    .globl vulkan_thunks, vulkan_thunk_targets
vulkan_thunks:
    .set i, 0
    .rept COUNT
    adrp x16, vulkan_thunk_targets
    ldr x16, [x16, #i * 8]
    mrs x17, tpidr_el0
    ldr x17, [x17, #TP_SLOT]
    ldr x18, [x17]
    br x16
    .set i, i + 1
    .endr

    .bss
    .balign 4096
vulkan_thunk_targets:
    .zero COUNT * 8

    .section .note.GNU-stack, "", %progbits
