// Kernel heap: dynamic memory from the end of the kernel to the end of RAM.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct HeapStats {
    uint32_t start, total;  // address and size in bytes
    uint32_t used, free;    // bytes, block headers not included
    uint32_t used_blocks, free_blocks;
    uint32_t largest_free;
};

void heap_init();
uint32_t heap_end();         // first byte after the kernel heap
void* kmalloc(size_t size);  // 16-byte aligned; nullptr if size is 0 or memory is full
void kfree(void* pointer);   // nullptr is allowed; panics on an invalid pointer
HeapStats heap_stats();
