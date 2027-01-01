// The MOD0 header every NSO has. It goes with guest.ld.
#pragma once

asm(R"(
    .section .text.head, "ax"
.Lhead:
    nop
    .word __mod0 - .Lhead
    .section .mod0, "a"
    .balign 8
    .hidden __mod0, _DYNAMIC, __bss_start, __bss_end
    .hidden __eh_frame_hdr_start, __eh_frame_hdr_end
__mod0:
    .ascii "MOD0"
    .word _DYNAMIC - __mod0
    .word __bss_start - __mod0
    .word __bss_end - __mod0
    .word __eh_frame_hdr_start - __mod0
    .word __eh_frame_hdr_end - __mod0
    .word __bss_start - __mod0
    .text
)");
