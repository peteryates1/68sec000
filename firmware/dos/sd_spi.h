#ifndef SD_SPI_H
#define SD_SPI_H

int           sd_init(void);              /* 0 = ok, else an error code */
int           sd_initialized(void);
int           sd_present(void);           /* card-detect switch */
int           sd_read_block(unsigned long lba, unsigned char *buf);
int           sd_write_block(unsigned long lba, const unsigned char *buf);
unsigned long sd_capacity_blocks(void);   /* 0 if unknown */

/* Data-block CRC16 checking. Off by default: it costs 4096 shifts a sector, and the count is
 * what matters, so enabling it never changes what a read returns. */
void          sd_crc_check(int on);
unsigned long sd_crc_errors(void);
void          sd_crc_reset(void);

#endif
