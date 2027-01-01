// Entries to diagnostics.cpp that the compiler cannot write.
#define TP_SLOT 16  // as in recomp_abi.S

    .text

// It comes from a stub with the name in x16, and x29 and x30 of the caller.
    .globl recomp_missing_import
    .hidden recomp_missing_import, recomp_report_missing_import
    .type recomp_missing_import, %function
recomp_missing_import:
    mov x0, x16
    mov x1, x30
    mov x2, x29
    b recomp_report_missing_import
    .size recomp_missing_import, . - recomp_missing_import

// A crash inside the game comes with its x18: the one of Android has to be restored before
// calling bionic. The one of the game comes back by itself on return from the signal.
    .globl recomp_signal_entry
    .hidden recomp_signal_entry, recomp_on_signal
    .type recomp_signal_entry, %function
recomp_signal_entry:
    mrs x9, tpidr_el0
    ldr x9, [x9, #TP_SLOT]
    cbz x9, 1f
    ldr x18, [x9]
1:  b recomp_on_signal
    .size recomp_signal_entry, . - recomp_signal_entry

    .section .note.GNU-stack, "", %progbits
