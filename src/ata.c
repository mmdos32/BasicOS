/* ata.c - read-only ATA disk driver: primary bus master, PIO, LBA28.
 * Polling only (no IRQ14 handler yet), and no writes: this is the first
 * step toward a persistent filesystem, so for now the disk can be
 * identified and read, never modified. */
#include <stdint.h>

#include "ata.h"
#include "io.h"

#define ATA_IO   0x1F0          /* primary bus I/O base */
#define ATA_CTRL 0x3F6          /* device control / alternate status */

#define REG_DATA    (ATA_IO + 0)
#define REG_ERROR   (ATA_IO + 1)
#define REG_COUNT   (ATA_IO + 2)
#define REG_LBA_LO  (ATA_IO + 3)
#define REG_LBA_MID (ATA_IO + 4)
#define REG_LBA_HI  (ATA_IO + 5)
#define REG_DRIVE   (ATA_IO + 6)
#define REG_STATUS  (ATA_IO + 7)
#define REG_CMD     (ATA_IO + 7)

#define SR_BSY 0x80
#define SR_DRDY 0x40
#define SR_DRQ 0x08
#define SR_ERR 0x01

#define CMD_IDENTIFY 0xEC
#define CMD_READ     0x20       /* READ SECTORS (with retry) */

static int present = 0;
static char model[41];
static uint32_t sectors = 0;

/* Poll until BSY clears; -1 on timeout (no drive / hung bus). */
static int wait_ready(void) {
    for (int i = 0; i < 1000000; i++)
        if (!(inb(REG_STATUS) & SR_BSY)) return 0;
    return -1;
}

/* Poll until the drive has data for us (DRQ), or errors out. */
static int wait_drq(void) {
    for (int i = 0; i < 1000000; i++) {
        uint8_t s = inb(REG_STATUS);
        if (s & SR_ERR) return -1;
        if (!(s & SR_BSY) && (s & SR_DRQ)) return 0;
    }
    return -1;
}

void ata_init(void) {
    present = 0;
    sectors = 0;
    model[0] = 0;

    outb(ATA_CTRL, 0x02);               /* nIEN: polling, no IRQ14 */
    outb(REG_DRIVE, 0xA0);              /* master, CHS mode for IDENTIFY */
    for (int i = 0; i < 4; i++) inb(ATA_CTRL);   /* ~400ns settle */

    if (inb(REG_STATUS) == 0xFF) return;         /* floating bus: no drive */
    if (wait_ready() < 0) return;

    outb(REG_COUNT, 0);
    outb(REG_LBA_LO, 0);
    outb(REG_LBA_MID, 0);
    outb(REG_LBA_HI, 0);
    outb(REG_CMD, CMD_IDENTIFY);

    if (inb(REG_STATUS) == 0) return;            /* no drive there */
    if (wait_ready() < 0) return;
    /* ATAPI devices answer IDENTIFY with an error and a signature in
     * LBA_MID/HI; we only want plain ATA disks. */
    if (inb(REG_LBA_MID) || inb(REG_LBA_HI)) return;
    if (wait_drq() < 0) return;

    uint16_t id[256];
    for (int i = 0; i < 256; i++) id[i] = inw(REG_DATA);

    /* model name: words 27..46, each word's bytes swapped, space-padded */
    int n = 0;
    for (int i = 27; i <= 46; i++) {
        model[n++] = (char)(id[i] >> 8);
        model[n++] = (char)(id[i] & 0xFF);
    }
    model[n] = 0;
    while (n > 0 && model[n - 1] == ' ') model[--n] = 0;

    sectors = (uint32_t)id[60] | ((uint32_t)id[61] << 16);  /* LBA28 total */
    present = 1;
}

int ata_present(void) { return present; }
const char *ata_model(void) { return model; }
uint32_t ata_sectors(void) { return sectors; }

int ata_read(uint32_t lba, uint8_t *buf) {
    if (!present || lba >= sectors) return -1;
    if (wait_ready() < 0) return -1;

    outb(REG_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));   /* master, LBA mode */
    for (int i = 0; i < 4; i++) inb(ATA_CTRL);
    outb(REG_ERROR, 0);
    outb(REG_COUNT, 1);
    outb(REG_LBA_LO, lba & 0xFF);
    outb(REG_LBA_MID, (lba >> 8) & 0xFF);
    outb(REG_LBA_HI, (lba >> 16) & 0xFF);
    outb(REG_CMD, CMD_READ);

    if (wait_drq() < 0) return -1;
    for (int i = 0; i < ATA_SECTOR_SIZE / 2; i++) {
        uint16_t w = inw(REG_DATA);
        buf[2 * i] = (uint8_t)(w & 0xFF);
        buf[2 * i + 1] = (uint8_t)(w >> 8);
    }
    return 0;
}
