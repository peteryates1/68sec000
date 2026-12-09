/* FatFs media glue. Same shape as the atari800-spinalhdl supervisor's sd_diskio.c, against this
 * board's SPI driver -- which is the point of using FatFs: the port is this file. */
#include "lib/fatfs/ff.h"
#include "lib/fatfs/diskio.h"
#include "sd_spi.h"

DSTATUS disk_status(BYTE drv)
{
    (void)drv;
    return sd_initialized() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE drv)
{
    (void)drv;
    return (sd_init() == 0) ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE drv, BYTE *buf, LBA_t sector, UINT count)
{
    UINT i;
    (void)drv;
    for (i = 0; i < count; i++)
        if (sd_read_block((unsigned long)sector + i, buf + 512 * i) != 0)
            return RES_ERROR;
    return RES_OK;
}

#if !FF_FS_READONLY
DRESULT disk_write(BYTE drv, const BYTE *buf, LBA_t sector, UINT count)
{
    UINT i;
    (void)drv;
    for (i = 0; i < count; i++)
        if (sd_write_block((unsigned long)sector + i, buf + 512 * i) != 0)
            return RES_ERROR;
    return RES_OK;
}

DWORD get_fattime(void)
{
    /* No RTC on this board. FF_FS_NORTC covers FatFs itself; this is only reached if writing
     * is ever enabled. */
    return ((DWORD)(2026 - 1980) << 25) | ((DWORD)1 << 21) | ((DWORD)1 << 16);
}
#endif

DRESULT disk_ioctl(BYTE drv, BYTE cmd, void *ptr)
{
    (void)drv;
    switch (cmd) {
    case CTRL_SYNC:
        return RES_OK;
    case GET_SECTOR_COUNT:
        *(LBA_t *)ptr = (LBA_t)sd_capacity_blocks();
        return RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)ptr = 512;
        return RES_OK;
    case GET_BLOCK_SIZE:
        *(DWORD *)ptr = 1;
        return RES_OK;
    }
    return RES_PARERR;
}
