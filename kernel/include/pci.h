// Minimal PCI bus enumeration (configuration space ports 0xCF8 / 0xCFC).
#pragma once
#include <stdint.h>

struct PciDevice {
    uint8_t bus, slot, func;
    uint16_t vendor_id, device_id;
    uint8_t class_code, subclass, irq_line;
    uint32_t bar0;
};

uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset);
void pci_write32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t value);
bool pci_find_device(uint16_t vendor, uint16_t device, PciDevice* out);
int pci_enumerate(PciDevice* out, int cap);  // function 0 of every present slot, buses 0..3
void pci_enable_bus_master(const PciDevice& dev);
