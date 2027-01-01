/* Layout of an NSO: text with MOD0 linked in, rodata and data aligned to a page. */
SECTIONS {
  . = 0;
  .text : { KEEP(*(.text.head)) *(.text .text.*) }
  .plt : { *(.plt) }
  . = ALIGN(0x1000);
  .rodata : { KEEP(*(.mod0)) *(.rodata .rodata.*) }
  .dynsym : { *(.dynsym) }
  .dynstr : { *(.dynstr) }
  .hash : { *(.hash) }
  .gnu.hash : { *(.gnu.hash) }
  .rela.dyn : { *(.rela.dyn) }
  .rela.plt : { *(.rela.plt) }
  .gcc_except_table : { *(.gcc_except_table .gcc_except_table.*) }
  .eh_frame_hdr : { HIDDEN(__eh_frame_hdr_start = .); *(.eh_frame_hdr) HIDDEN(__eh_frame_hdr_end = .); }
  .eh_frame : { *(.eh_frame) }
  HIDDEN(__rodata_end = .);
  . = ALIGN(0x1000);
  .data : { *(.data .data.*) }
  .init_array : {
    HIDDEN(__init_array_start = .);
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*))) KEEP(*(.init_array))
    HIDDEN(__init_array_end = .);
  }
  .dynamic : { *(.dynamic) }
  .got : { *(.got) *(.got.plt) }
  HIDDEN(__data_end = .);
  . = ALIGN(0x1000);
  HIDDEN(__bss_start = .);
  .bss (NOLOAD) : { *(.bss .bss.* COMMON) }
  HIDDEN(__bss_end = .);
}
