/* elftest.ld - link the ELF test program as a static executable at
 * 0x800000 (ELF_PROG_START in src/elf.h), the start of the user
 * program region. Plain sections only: ld builds one PT_LOAD per
 * section group, which is all the loader needs. */
ENTRY(_start)

SECTIONS
{
    . = 0x800000;

    .text : { *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    .bss : { *(.bss .bss.*) *(COMMON) }
}
