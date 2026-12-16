// First-fit free-list allocator.
//
// The heap is one unbroken row of blocks, each a 16-byte header followed by its
// data. kmalloc takes the first free block that is big enough and splits off
// what it does not need. kfree merges a block with free neighbours, so memory
// does not stay broken into small pieces.
#include "heap.h"
#include "bootinfo.h"
#include "cpu.h"
#include "panic.h"

extern "C" char __kernel_end[];  // from kernel/linker.ld

namespace {
constexpr uint32_t ALIGNMENT = 16;
constexpr uint32_t MAX_HEAP_BYTES = 16 * 1024 * 1024;  // leave remaining RAM for PMM/VMM
constexpr uint32_t USED = 0x44455355;  // the bytes "USED"
constexpr uint32_t FREE = 0x45455246;  // the bytes "FREE"

struct Block {
    uint32_t state;  // USED or FREE; anything else means corruption
    uint32_t size;   // data bytes, a multiple of ALIGNMENT
    Block* previous;
    Block* next;

    char* data() { return reinterpret_cast<char*>(this + 1); }
};
static_assert(sizeof(Block) == ALIGNMENT, "the header must keep data aligned");

Block* first;
uint32_t heap_start, heap_size;

// Joins a block with the one after it.
void absorb_next(Block* block) {
    Block* next = block->next;
    block->size += sizeof(Block) + next->size;
    block->next = next->next;
    if (block->next) block->next->previous = block;
    next->state = 0;  // a stale pointer to this header must not look valid
}
}  // namespace

void heap_init() {
    uint32_t start = (reinterpret_cast<uint32_t>(__kernel_end) + ALIGNMENT - 1) & ~(ALIGNMENT - 1);

    // Use the part of the usable RAM region holding the kernel that lies after it.
    const BootInfo* info = boot_info();
    if (info->magic != BOOT_MAGIC) panic("Missing boot info");
    uint64_t end = 0;
    uint32_t count = info->count > 32 ? 32 : info->count;
    for (uint32_t i = 0; i < count; i++) {
        const E820Entry& entry = info->entries[i];
        if (entry.type == E820_USABLE && entry.base <= start && entry.base + entry.length > start) {
            end = entry.base + entry.length;
        }
    }
    if (end > 0xFFFFF000) end = 0xFFFFF000;  // 32-bit pointers reach no further
    if (end < static_cast<uint64_t>(start) + 2 * sizeof(Block)) panic("No memory for the heap");

    uint32_t available = (static_cast<uint32_t>(end) - start) & ~4095u;
    uint32_t target = available / 2;
    if (target > MAX_HEAP_BYTES) target = MAX_HEAP_BYTES;
    if (target < 2 * 4096u) target = available;
    heap_start = start;
    heap_size = target & ~4095u;
    first = reinterpret_cast<Block*>(start);
    *first = {FREE, heap_size - static_cast<uint32_t>(sizeof(Block)), nullptr, nullptr};
}

uint32_t heap_end() { return heap_start + heap_size; }

void* kmalloc(size_t size) {
    InterruptLock lock;
    if (size == 0 || size > heap_size) return nullptr;
    uint32_t needed = (size + ALIGNMENT - 1) & ~(ALIGNMENT - 1);

    for (Block* block = first; block; block = block->next) {
        if (block->state != FREE || block->size < needed) continue;
        if (block->size >= needed + sizeof(Block) + ALIGNMENT) {
            Block* rest = reinterpret_cast<Block*>(block->data() + needed);
            *rest = {FREE, block->size - needed - static_cast<uint32_t>(sizeof(Block)), block, block->next};
            if (rest->next) rest->next->previous = rest;
            block->next = rest;
            block->size = needed;
        }
        block->state = USED;
        return block->data();
    }
    return nullptr;
}

void kfree(void* pointer) {
    InterruptLock lock;
    if (!pointer) return;
    uint32_t address = reinterpret_cast<uint32_t>(pointer);
    if (address % ALIGNMENT || address < heap_start + sizeof(Block) || address >= heap_start + heap_size) {
        panic("kfree: not a heap pointer");
    }
    Block* block = static_cast<Block*>(pointer) - 1;
    if (block->state == FREE) panic("kfree: block freed twice");
    if (block->state != USED) panic("kfree: corrupted block");

    block->state = FREE;
    if (block->next && block->next->state == FREE) absorb_next(block);
    if (block->previous && block->previous->state == FREE) absorb_next(block->previous);
}

HeapStats heap_stats() {
    InterruptLock lock;
    HeapStats stats = {};
    stats.start = heap_start;
    stats.total = heap_size;
    for (Block* block = first; block; block = block->next) {
        if (block->state == USED) {
            stats.used += block->size;
            stats.used_blocks++;
        } else if (block->state == FREE) {
            stats.free += block->size;
            stats.free_blocks++;
            if (block->size > stats.largest_free) stats.largest_free = block->size;
        } else {
            panic("Heap is corrupted");
        }
    }
    return stats;
}
