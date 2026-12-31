/* Boot code runs from U4 (0xA0000000); everything else is copied to RAM. */
OUTPUT_ARCH(sh)
ENTRY(_boot)
MEMORY {
  rom (rx)  : ORIGIN = 0x00000000, LENGTH = 0x100000
  ram (rwx) : ORIGIN = 0x8C000000, LENGTH = 0xF00000
}
SECTIONS {
  .boot 0x00000000 : { *(.boot) . = ALIGN(16); } > rom
  _rom_image = LOADADDR(.vectors);
  .vectors 0x8C000000 : { __ram_start = .; *(.vectors) . = 0x800; } > ram AT > rom
  /* Padded to 0x8C004000: MAME hooks the dsmbl idle counter at 0x0C002310 and
     its recompiler crashes when code or tables sit there. */
  .status 0x8C000800 : { *(.status) . = 0x3800; } > ram AT > rom
  .text : { *(.text*) *(.rodata*) . = ALIGN(16); } > ram AT > rom
  .data : { *(.data*) . = ALIGN(16); __data_end = .; } > ram AT > rom
  .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(16); __bss_end = .; } > ram
  /DISCARD/ : { *(.comment) *(.eh_frame*) }
}
