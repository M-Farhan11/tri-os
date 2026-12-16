#include "kstat.h"
#include "ata.h"
#include "cpu.h"
#include "ports.h"

namespace {
constexpr uint16_t ATA_DATA      = 0x1F0;
constexpr uint16_t ATA_SECCOUNT  = 0x1F2;
constexpr uint16_t ATA_LBA_LOW   = 0x1F3;
constexpr uint16_t ATA_LBA_MID   = 0x1F4;
constexpr uint16_t ATA_LBA_HIGH  = 0x1F5;
constexpr uint16_t ATA_DRIVE     = 0x1F6;
constexpr uint16_t ATA_STATUS    = 0x1F7;
constexpr uint16_t ATA_COMMAND   = 0x1F7;
constexpr uint16_t ATA_CONTROL   = 0x3F6;

constexpr uint8_t SR_ERR  = 0x01;
constexpr uint8_t SR_DRQ  = 0x08;
constexpr uint8_t SR_DF   = 0x20;
constexpr uint8_t SR_BSY  = 0x80;

constexpr uint8_t CMD_READ_PIO    = 0x20;
constexpr uint8_t CMD_WRITE_PIO   = 0x30;
constexpr uint8_t CMD_CACHE_FLUSH = 0xE7;
constexpr uint8_t CMD_IDENTIFY    = 0xEC;

constexpr int POLL_LIMIT = 500000;

bool ready = false;
uint32_t total_sectors = 0;

void io_delay() {
    for (int i = 0; i < 4; i++) inb(ATA_CONTROL);
}

bool wait_not_busy() {
    for (int i = 0; i < POLL_LIMIT; i++) {
        uint8_t st = inb(ATA_STATUS);
        if (!(st & SR_BSY)) return true;
    }
    return false;
}

bool wait_drq() {
    for (int i = 0; i < POLL_LIMIT; i++) {
        uint8_t st = inb(ATA_STATUS);
        if (st & (SR_ERR | SR_DF)) return false;
        if (!(st & SR_BSY) && (st & SR_DRQ)) return true;
    }
    return false;
}

void select_lba28(uint32_t lba, uint8_t count) {
    outb(ATA_DRIVE, static_cast<uint8_t>(0xE0 | ((lba >> 24) & 0x0F)));
    io_delay();
    outb(ATA_SECCOUNT, count);
    outb(ATA_LBA_LOW, static_cast<uint8_t>(lba & 0xFF));
    outb(ATA_LBA_MID, static_cast<uint8_t>((lba >> 8) & 0xFF));
    outb(ATA_LBA_HIGH, static_cast<uint8_t>((lba >> 16) & 0xFF));
}
}  // namespace

void ata_init() {
    InterruptLock lock;
    ready = false;
    total_sectors = 0;

    outb(ATA_CONTROL, 0x02);  // disable IDE IRQ (we poll cleanly)
    if (inb(ATA_STATUS) == 0xFF) return;  // floating bus: no controller

    outb(ATA_DRIVE, 0xA0);
    io_delay();
    outb(ATA_SECCOUNT, 0);
    outb(ATA_LBA_LOW, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HIGH, 0);
    outb(ATA_COMMAND, CMD_IDENTIFY);
    io_delay();

    uint8_t st = inb(ATA_STATUS);
    if (st == 0 || st == 0xFF) return;
    if (!wait_not_busy()) return;
    if (inb(ATA_LBA_MID) != 0 || inb(ATA_LBA_HIGH) != 0) return;  // not plain ATA
    if (!wait_drq()) return;

    uint16_t id[256];
    for (int i = 0; i < 256; i++) id[i] = inw(ATA_DATA);
    total_sectors = static_cast<uint32_t>(id[60]) | (static_cast<uint32_t>(id[61]) << 16);
    if (total_sectors > 0x0FFFFFFFu) total_sectors = 0x0FFFFFFFu;  // LBA28 limit
    ready = total_sectors > 0;
}

bool ata_ready() { return ready; }
uint32_t ata_sector_count() { return total_sectors; }

namespace {
bool read_sector(uint32_t lba, void* buffer) {
    if (!ready || !buffer || lba >= total_sectors) return false;
    InterruptLock lock;
    if (!wait_not_busy()) return false;
    select_lba28(lba, 1);
    outb(ATA_COMMAND, CMD_READ_PIO);
    io_delay();
    if (!wait_drq()) return false;

    uint16_t* words = static_cast<uint16_t*>(buffer);
    for (int i = 0; i < 256; i++) words[i] = inw(ATA_DATA);
    return true;
}

bool write_sector(uint32_t lba, const void* buffer) {
    if (!ready || !buffer || lba >= total_sectors) return false;
    InterruptLock lock;
    if (!wait_not_busy()) return false;
    select_lba28(lba, 1);
    outb(ATA_COMMAND, CMD_WRITE_PIO);
    io_delay();
    if (!wait_drq()) return false;

    const uint16_t* words = static_cast<const uint16_t*>(buffer);
    for (int i = 0; i < 256; i++) outw(ATA_DATA, words[i]);
    outb(ATA_COMMAND, CMD_CACHE_FLUSH);
    return wait_not_busy();
}
}  // namespace

// Count every transfer and every device/timeout error for System Diagnostics.
bool ata_read(uint32_t lba, void* buffer) {
    bool ok = read_sector(lba, buffer);
    if (ok) kstats.ata_reads++; else if (ready) kstats.ata_errors++;
    return ok;
}

bool ata_write(uint32_t lba, const void* buffer) {
    bool ok = write_sector(lba, buffer);
    if (ok) kstats.ata_writes++; else if (ready) kstats.ata_errors++;
    return ok;
}
