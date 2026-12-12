/* C images for this board, linked just above the exception vector table.
 *
 * Unlike ram.ld (which only ever had to place .text for hand-written assembly) this carries
 * .data and .bss, because C needs them. .bss is NOBITS so objcopy -O binary drops it from the
 * end of the image; cstart.S zeroes it at run time from the symbols below.
 *
 * The ASSERT covers the whole footprint including .bss, not just the loaded bytes: an image that
 * fits on disk but whose statics reach into the monitor's variables at $17F000 would corrupt the
 * prompt it is going to return to.
 */
ENTRY(_start)

SECTIONS
{
  . = 0x101000;

  .text : {
    *(.text)
    *(.text.*)
  }
  /* For code that checksums its own text: a suite that hunts stray writes checks itself too. */
  __text_end = .;

  .rodata : {
    *(.rodata)
    *(.rodata.*)
  }

  . = ALIGN(4);
  .data : {
    *(.data)
    *(.data.*)
  }

  . = ALIGN(4);
  __bss_start = .;
  .bss (NOLOAD) : {
    *(.bss)
    *(.bss.*)
    *(COMMON)
  }
  . = ALIGN(4);
  __bss_end = .;

  . = ASSERT(. <= 0x17F000, "image plus .bss overruns the monitor's variables at $17F000");

  /DISCARD/ : { *(.comment) *(.note*) }
}
