// Physical memory manager: 4 KB page-frame bitmap built from BIOS E820.
#pragma once
#include <stdint.h>

constexpr uint32_t PAGE_SIZE = 4096;

struct PmmStats {
    uint32_t total_frames;
    uint32_t used_frames;
    uint32_t free_frames;
};

void pmm_init(uint32_t kernel_heap_end);
uint32_t pmm_alloc();              // returns physical address (4 KB aligned), or 0 if OOM
void pmm_free(uint32_t phys);
PmmStats pmm_stats();
