#include "e1000.h"
#include "asmlib.h"
#include "cpu.h"
#include "pci.h"
#include "pmm.h"
#include "vmm.h"

namespace {
constexpr uint32_t E1000_MMIO_VIRT = 0xF2000000;
constexpr uint32_t E1000_MMIO_PAGES = 32;  // 128 KB

constexpr uint32_t REG_CTRL   = 0x0000;
constexpr uint32_t REG_STATUS = 0x0008;
constexpr uint32_t REG_EERD   = 0x0014;
constexpr uint32_t REG_ICR    = 0x00C0;
constexpr uint32_t REG_IMS    = 0x00D0;
constexpr uint32_t REG_RCTL   = 0x0100;
constexpr uint32_t REG_TCTL   = 0x0400;
constexpr uint32_t REG_TIPG   = 0x0410;
constexpr uint32_t REG_RDBAL  = 0x2800;
constexpr uint32_t REG_RDBAH  = 0x2804;
constexpr uint32_t REG_RDLEN  = 0x2808;
constexpr uint32_t REG_RDH    = 0x2810;
constexpr uint32_t REG_RDT    = 0x2818;
constexpr uint32_t REG_TDBAL  = 0x3800;
constexpr uint32_t REG_TDBAH  = 0x3804;
constexpr uint32_t REG_TDLEN  = 0x3808;
constexpr uint32_t REG_TDH    = 0x3810;
constexpr uint32_t REG_TDT    = 0x3818;
constexpr uint32_t REG_RAL    = 0x5400;
constexpr uint32_t REG_RAH    = 0x5404;

constexpr int RX_COUNT = 16;
constexpr int TX_COUNT = 8;

struct [[gnu::packed]] RxDesc {
    uint64_t addr;
    uint16_t length;
    uint16_t checksum;
    uint8_t status;
    uint8_t errors;
    uint16_t special;
};

struct [[gnu::packed]] TxDesc {
    uint64_t addr;
    uint16_t length;
    uint8_t cso;
    uint8_t cmd;
    uint8_t status;
    uint8_t css;
    uint16_t special;
};

volatile uint8_t* mmio = nullptr;
bool ready = false;
uint8_t mac_addr[6];

alignas(16) RxDesc rx_ring[RX_COUNT];
alignas(16) TxDesc tx_ring[TX_COUNT];
uint32_t rx_bufs[RX_COUNT];
uint32_t tx_bufs[TX_COUNT];
uint32_t rx_cur = 0;
uint32_t tx_cur = 0;

inline uint32_t reg_read(uint32_t off) {
    return *reinterpret_cast<volatile uint32_t*>(mmio + off);
}

inline void reg_write(uint32_t off, uint32_t val) {
    *reinterpret_cast<volatile uint32_t*>(mmio + off) = val;
}

uint16_t read_eeprom(uint8_t addr) {
    reg_write(REG_EERD, 1u | (static_cast<uint32_t>(addr) << 8));
    for (int i = 0; i < 10000; i++) {
        uint32_t v = reg_read(REG_EERD);
        if (v & (1u << 4)) return static_cast<uint16_t>(v >> 16);
    }
    return 0;
}
}  // namespace

bool e1000_init() {
    ready = false;
    PciDevice dev = {};
    if (!pci_find_device(0x8086, 0x100E, &dev)) return false;

    uint32_t phys = dev.bar0 & ~0xFu;
    if (!phys) return false;
    pci_enable_bus_master(dev);

    for (uint32_t i = 0; i < E1000_MMIO_PAGES; i++) {
        if (!vmm_map(E1000_MMIO_VIRT + i * PAGE_SIZE, phys + i * PAGE_SIZE,
                     PAGE_PRESENT | PAGE_WRITE)) {
            return false;
        }
    }
    mmio = reinterpret_cast<volatile uint8_t*>(E1000_MMIO_VIRT);

    // Reset and clear interrupts (polled RX/TX).
    reg_write(REG_CTRL, reg_read(REG_CTRL) | (1u << 26));
    for (volatile int i = 0; i < 100000; i++) {}
    reg_write(REG_IMS, 0);
    reg_read(REG_ICR);
    reg_write(REG_CTRL, reg_read(REG_CTRL) | (1u << 6));  // SLU: set link up

    // Read MAC from EEPROM or RAL/RAH.
    uint16_t w0 = read_eeprom(0);
    if (w0 != 0 && w0 != 0xFFFF) {
        uint16_t w1 = read_eeprom(1);
        uint16_t w2 = read_eeprom(2);
        mac_addr[0] = static_cast<uint8_t>(w0 & 0xFF);
        mac_addr[1] = static_cast<uint8_t>(w0 >> 8);
        mac_addr[2] = static_cast<uint8_t>(w1 & 0xFF);
        mac_addr[3] = static_cast<uint8_t>(w1 >> 8);
        mac_addr[4] = static_cast<uint8_t>(w2 & 0xFF);
        mac_addr[5] = static_cast<uint8_t>(w2 >> 8);
    } else {
        uint32_t ral = reg_read(REG_RAL);
        uint32_t rah = reg_read(REG_RAH);
        mac_addr[0] = static_cast<uint8_t>(ral);
        mac_addr[1] = static_cast<uint8_t>(ral >> 8);
        mac_addr[2] = static_cast<uint8_t>(ral >> 16);
        mac_addr[3] = static_cast<uint8_t>(ral >> 24);
        mac_addr[4] = static_cast<uint8_t>(rah);
        mac_addr[5] = static_cast<uint8_t>(rah >> 8);
    }

    for (int i = 0; i < RX_COUNT; i++) {
        rx_bufs[i] = pmm_alloc();
        if (!rx_bufs[i]) return false;
        memset(reinterpret_cast<void*>(rx_bufs[i]), 0, PAGE_SIZE);
        rx_ring[i] = {};
        rx_ring[i].addr = rx_bufs[i];
    }
    for (int i = 0; i < TX_COUNT; i++) {
        tx_bufs[i] = pmm_alloc();
        if (!tx_bufs[i]) return false;
        memset(reinterpret_cast<void*>(tx_bufs[i]), 0, PAGE_SIZE);
        tx_ring[i] = {};
        tx_ring[i].addr = tx_bufs[i];
        tx_ring[i].status = 1;  // DD = ready
    }

    reg_write(REG_RDBAL, reinterpret_cast<uint32_t>(rx_ring));
    reg_write(REG_RDBAH, 0);
    reg_write(REG_RDLEN, sizeof(rx_ring));
    reg_write(REG_RDH, 0);
    reg_write(REG_RDT, RX_COUNT - 1);
    rx_cur = 0;
    // EN | SBP | UPE | MPE | BAM | BSIZE=2048 | SECRC
    reg_write(REG_RCTL, (1u << 1) | (1u << 3) | (1u << 4) | (1u << 15) | (1u << 26));

    reg_write(REG_TDBAL, reinterpret_cast<uint32_t>(tx_ring));
    reg_write(REG_TDBAH, 0);
    reg_write(REG_TDLEN, sizeof(tx_ring));
    reg_write(REG_TDH, 0);
    reg_write(REG_TDT, 0);
    tx_cur = 0;
    reg_write(REG_TCTL, (1u << 1) | (1u << 3) | (15u << 4) | (64u << 12));  // EN | PSP
    reg_write(REG_TIPG, 0x0060200Au);

    ready = true;
    return true;
}

bool e1000_ready() { return ready; }
bool e1000_link_up() { return ready && (reg_read(REG_STATUS) & 2u) != 0; }
void e1000_mac(uint8_t out[6]) { memcpy(out, mac_addr, 6); }

bool e1000_send(const void* data, uint16_t len) {
    if (!ready || !data || len == 0 || len > 1514) return false;
    InterruptLock lock;
    TxDesc& d = tx_ring[tx_cur];
    for (int i = 0; i < 100000 && !(d.status & 1); i++) {}
    if (!(d.status & 1)) return false;

    memcpy(reinterpret_cast<void*>(tx_bufs[tx_cur]), data, len);
    d.length = len;
    d.cmd = (1u << 0) | (1u << 1) | (1u << 3);  // EOP | IFCS | RS
    d.status = 0;
    tx_cur = (tx_cur + 1) % TX_COUNT;
    reg_write(REG_TDT, tx_cur);
    return true;
}

int e1000_recv(void* out, uint16_t cap) {
    if (!ready || !out || cap == 0) return 0;
    InterruptLock lock;
    RxDesc& d = rx_ring[rx_cur];
    if (!(d.status & 1)) return 0;

    uint16_t len = d.length;
    if (len > cap) len = cap;
    memcpy(out, reinterpret_cast<const void*>(rx_bufs[rx_cur]), len);

    d.status = 0;
    uint32_t old = rx_cur;
    rx_cur = (rx_cur + 1) % RX_COUNT;
    reg_write(REG_RDT, old);
    return len;
}
