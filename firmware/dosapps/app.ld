/* DOS programs link at $120000, where the shell's `run` and `go` load them.
 *
 * A fixed address rather than a relocation table, which is the decision recorded in the README:
 * it gets programs running without a loader that has to understand an executable format, and
 * relocation can be added later without changing the system call interface.
 *
 * $160000 is the ceiling (256KB of program space) and the monitor's variables start at $17F000,
 * so the ASSERT leaves room for the stack both the DOS and the program are sharing.
 */
ENTRY(_start)

SECTIONS
{
  . = 0x120000;

  .text   : { *(.text) *(.text.*) }
  .rodata : { *(.rodata) *(.rodata.*) }
  . = ALIGN(4);
  .data   : { *(.data) *(.data.*) }
  . = ALIGN(4);
  __bss_start = .;
  .bss (NOLOAD) : { *(.bss) *(.bss.*) *(COMMON) }
  . = ALIGN(4);
  __bss_end = .;

  . = ASSERT(. <= 0x160000, "program plus .bss overruns its 256KB region");

  /DISCARD/ : { *(.comment) *(.note*) }
}
