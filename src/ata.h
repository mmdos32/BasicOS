/* ata.h - read-only ATA disk driver (primary bus, master drive, PIO). */
#ifndef BASIC_ATA_H
#define BASIC_ATA_H

#include <stdint.h>

#define ATA_SECTOR_SIZE 512

/* Probe the primary master with IDENTIFY. Call once at boot. */
void ata_init(void);

int ata_present(void);                 /* 1 if a disk answered IDENTIFY */
const char *ata_model(void);           /* model string from IDENTIFY */
uint32_t ata_sectors(void);            /* total LBA28 sectors (0 if none) */

/* Read one 512-byte sector by LBA into buf. 0 on success, -1 on error. */
int ata_read(uint32_t lba, uint8_t *buf);

#endif
