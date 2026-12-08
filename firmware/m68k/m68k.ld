/* The boot ROM is mapped at $000000 by M68kGlueTop's decode (region $0), and the 68000's reset
 * sequence reads its initial SSP and PC from the first eight bytes there. So everything links at
 * absolute zero, and the vector table has to be the first thing in .text -- boot.S puts it
 * there, and there is no other input section that could land ahead of it.
 *
 * Output is a single contiguous blob; objcopy -O binary then gives the image the generator bakes
 * into the FPGA's M9K. No .data or .bss: stage 1 has no writable storage at all, and a linker
 * error here is the right outcome if that ever stops being true by accident.
 */
ENTRY(_start)

SECTIONS
{
  . = 0x0;
  .text : {
    *(.text)
    *(.text.*)
    *(.rodata)
    *(.rodata.*)
  }
  /DISCARD/ : { *(.comment) *(.note*) }
}
