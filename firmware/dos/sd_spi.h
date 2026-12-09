#ifndef SD_SPI_H
#define SD_SPI_H

int           sd_init(void);              /* 0 = ok, else an error code */
int           sd_initialized(void);
int           sd_present(void);           /* card-detect switch */
int           sd_read_block(unsigned long lba, unsigned char *buf);
int           sd_write_block(unsigned long lba, const unsigned char *buf);
unsigned long sd_capacity_blocks(void);   /* 0 if unknown */

#endif
