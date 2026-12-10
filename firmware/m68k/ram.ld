/* Images for the serial loader link at $100000, the base of the SRAM and tools/m68kload.py's
 * default load address. Nothing here is position-independent, so the link address and the load
 * address have to agree -- which is exactly what hello.S prints, so a mismatch is visible
 * rather than merely fatal.
 *
 * The region above $17F000 is the monitor's: its line buffer at $17F000 and its stack growing
 * down from $180000. Both the monitor and the host tool refuse a load that would reach it, but
 * nothing stops a *linked* image from being too big, so the length check here is the backstop.
 */
ENTRY(_start)

SECTIONS
{
  . = 0x101000;
  .text : {
    *(.text)
    *(.text.*)
    *(.rodata)
    *(.rodata.*)
  }
  . = ASSERT(. <= 0x17F000, "image overruns the monitor's variables at $17F000");
  /DISCARD/ : { *(.comment) *(.note*) }
}
