/* Link script for ported C programs: linked at 0, because they are relocatable -- tools/elf2prg.py
 * turns the result, which must be linked with --emit-relocs (-Wl,-q), into an Atari-format
 * executable that the DOS places and relocates (dosabi.h). crt0.o must be the first object, so
 * that _start is the first byte of the text: that is where the DOS calls it.
 *
 * The heap and the stack are not here. They are whatever the DOS gives the program, which crt0.S
 * reads from the basepage. */
ENTRY(_start)

SECTIONS
{
  . = 0;

  .text   : { *(.text) *(.text.*) }
  .rodata : { *(.rodata) *(.rodata.*) }
  . = ALIGN(4);
  .data   : { *(.data) *(.data.*) }
  . = ALIGN(4);
  .bss (NOLOAD) : { *(.bss) *(.bss.*) *(COMMON) }

  /DISCARD/ : { *(.comment) *(.note*) }
}
