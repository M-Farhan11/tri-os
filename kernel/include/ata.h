// Primary ATA PIO block device driver (LBA28, 512-byte sectors).
#pragma once
#include <stdint.h>

constexpr uint32_t ATA_SECTOR_SIZE = 512;

void ata_init();
bool ata_ready();
uint32_t ata_sector_count();
bool ata_read(uint32_t lba, void* buffer);         // reads 1 sector (512 bytes)
bool ata_write(uint32_t lba, const void* buffer);  // writes 1 sector and flushes
