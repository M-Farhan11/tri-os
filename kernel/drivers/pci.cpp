#include "pci.h"
#include "ports.h"

namespace {
constexpr uint16_t PCI_CONFIG_ADDR = 0xCF8;
constexpr uint16_t PCI_CONFIG_DATA = 0xCFC;

uint32_t config_addr(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    return (1u << 31) | (static_cast<uint32_t>(bus) << 16) |
           (static_cast<uint32_t>(slot & 0x1F) << 11) |
           (static_cast<uint32_t>(func & 0x07) << 8) | (offset & 0xFCu);
}

uint32_t inl_port(uint16_t port) {
    uint32_t val;
    asm volatile("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

void outl_port(uint16_t port, uint32_t val) {
    asm volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}
}  // namespace

uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    outl_port(PCI_CONFIG_ADDR, config_addr(bus, slot, func, offset));
    return inl_port(PCI_CONFIG_DATA);
}

void pci_write32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value) {
    outl_port(PCI_CONFIG_ADDR, config_addr(bus, slot, func, offset));
    outl_port(PCI_CONFIG_DATA, value);
}

bool pci_find_device(uint16_t vendor, uint16_t device, PciDevice* out) {
    for (uint16_t bus = 0; bus < 4; bus++) {
        for (uint8_t slot = 0; slot < 32; slot++) {
            uint32_t id = pci_read32(static_cast<uint8_t>(bus), slot, 0, 0x00);
            if ((id & 0xFFFFu) != vendor || ((id >> 16) & 0xFFFFu) != device) continue;
            if (out) {
                out->bus = static_cast<uint8_t>(bus);
                out->slot = slot;
                out->func = 0;
                out->vendor_id = vendor;
                out->device_id = device;
                uint32_t cls = pci_read32(out->bus, slot, 0, 0x08);
                out->class_code = static_cast<uint8_t>(cls >> 24);
                out->subclass = static_cast<uint8_t>(cls >> 16);
                out->bar0 = pci_read32(out->bus, slot, 0, 0x10);
                out->irq_line = static_cast<uint8_t>(pci_read32(out->bus, slot, 0, 0x3C) & 0xFFu);
            }
            return true;
        }
    }
    return false;
}

void pci_enable_bus_master(const PciDevice& dev) {
    uint32_t cmd = pci_read32(dev.bus, dev.slot, dev.func, 0x04);
    cmd |= (1u << 2) | (1u << 1) | (1u << 0);  // bus master + memory + I/O space
    pci_write32(dev.bus, dev.slot, dev.func, 0x04, cmd);
}
