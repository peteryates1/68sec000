/* The boot ROM links at $E00000, not at zero, and that is the whole trick behind handing the
 * vector table over to RAM.
 *
 * The 68000 reads its initial SSP from $000000 and its initial PC from $000004, and M68kGlueTop
 * puts the ROM there until the remap. Those eight bytes are the only thing that has to be at
 * zero -- and because the vector table is the first thing in .text, the PC fetched from $000004
 * is this ROM's `_start` at $E0xxxx. So ROM code executes from $E00000 from its very first
 * instruction and never from region 0 at all, which means it can switch RAM in at zero without
 * the ground moving under the code doing the switching.
 *
 * The vector table has to be first in .text -- boot.S puts it there, and there is no other input
 * section that could land ahead of it.
 *
 * Output is a single contiguous blob; objcopy -O binary then gives the image the generator bakes
 * into the FPGA's M9K. No .data or .bss: stage 1 has no writable storage at all, and a linker
 * error here is the right outcome if that ever stops being true by accident.
 */
ENTRY(_start)

SECTIONS
{
  . = 0xE00000;
  .text : {
    *(.text)
    *(.text.*)
    *(.rodata)
    *(.rodata.*)
  }
  /DISCARD/ : { *(.comment) *(.note*) }
}
