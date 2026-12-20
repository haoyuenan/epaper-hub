#include "ff.h"
#include "diskio.h"
#include "sd_spi.h"
#include "hardware/watchdog.h"

DSTATUS disk_status(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return sd_spi_ready() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return sd_spi_init() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0) return RES_PARERR;
    if (!sd_spi_ready()) return RES_NOTRDY;
    for (UINT i = 0; i < count; i++) {
        watchdog_update();
        if (!sd_spi_read((uint32_t)(sector + i), buff + (i * 512u))) return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0) return RES_PARERR;
    if (!sd_spi_ready()) return RES_NOTRDY;
    for (UINT i = 0; i < count; i++) {
        watchdog_update();
        if (!sd_spi_write((uint32_t)(sector + i), buff + (i * 512u))) return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0) return RES_PARERR;
    switch (cmd) {
        case CTRL_SYNC: return RES_OK;
        case GET_SECTOR_COUNT: *(LBA_t *)buff = sd_spi_sector_count(); return RES_OK;
        case GET_SECTOR_SIZE: *(WORD *)buff = 512; return RES_OK;
        case GET_BLOCK_SIZE: *(DWORD *)buff = 1; return RES_OK;
        default: return RES_PARERR;
    }
}

DWORD get_fattime(void) { return 0; }
