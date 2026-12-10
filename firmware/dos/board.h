/* Board I/O for the MC68SEC000 + CoreEP4CE6. Mirrors the boot ROM's memory map (see
 * hdl/.../M68kGlueTop.scala): every register is at an ODD address so that a byte access
 * asserts /LDS and lands on D7-D0. */
#ifndef BOARD_H
#define BOARD_H

#define IOBASE      0xF00000UL
#define UART_DATA   (*(volatile unsigned char *)(IOBASE + 1))
#define UART_STAT   (*(volatile unsigned char *)(IOBASE + 3))
#define SPI_DATA    (*(volatile unsigned char *)(IOBASE + 5))
#define SPI_STAT    (*(volatile unsigned char *)(IOBASE + 7))
#define SPI_CTL     (*(volatile unsigned char *)(IOBASE + 9))
/* Programmable SPI half-period: rate = 50MHz / (2 * (v + 1)), so 63 is 391kHz, 7 is 3.125MHz
 * and 1 is 12.5MHz. Writing 0 hands control back to the SPI_FAST bit, which is what the boot
 * ROM uses and what the hardware comes up in. */
#define SPI_DIV     (*(volatile unsigned char *)(IOBASE + 13))

#define UART_RXRDY  0x01
#define UART_TXBUSY 0x02

#define SPI_BUSY    0x01
#define SPI_CDPIN   0x02    /* card-detect pin level: 0 = card present (active low) */
#define SPI_CS      0x01    /* select the card */
#define SPI_FAST    0x02    /* 3.125MHz instead of 391kHz */

void con_putc(char c);
int  con_getc(void);
int  con_gets(char *buf, int max);
void con_puts(const char *s);
void con_puthex8(unsigned char v);
void con_puthex32(unsigned long v);
void con_putdec(unsigned long v);

#endif
