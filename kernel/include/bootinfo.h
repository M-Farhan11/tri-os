// Data left at 0x500 by boot/stage2.asm. Keep both files in step.
#pragma once
#include <stdint.h>

constexpr uint32_t BOOT_MAGIC = 0x4F495254;  // "TRIO"
constexpr uint32_t E820_USABLE = 1;

struct [[gnu::packed]] E820Entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t attributes;
};

struct [[gnu::packed]] BootInfo {
    uint32_t magic;
    uint32_t count;
    E820Entry entries[32];
};

// The volatile read stops the compiler from assuming what a fixed low address holds.
inline const BootInfo* boot_info() {
    static const volatile uintptr_t address = 0x500;
    return reinterpret_cast<const BootInfo*>(address);
}
