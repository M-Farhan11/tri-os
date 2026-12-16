#include "pmm.h"
#include "asmlib.h"
#include "bootinfo.h"
#include "cpu.h"
#include "panic.h"

namespace {
// Supports up to 256 MB physical RAM (65,536 frames -> 8 KB bitmap in .bss).
constexpr uint32_t MAX_FRAMES = 65536;
constexpr uint32_t BITMAP_WORDS = MAX_FRAMES / 32;

uint32_t bitmap[BITMAP_WORDS];
uint32_t managed_frames;
uint32_t used_count;

bool test_frame(uint32_t frame) { return (bitmap[frame / 32] & (1u << (frame % 32))) != 0; }
void set_frame(uint32_t frame) { bitmap[frame / 32] |= 1u << (frame % 32); }
void clear_frame(uint32_t frame) { bitmap[frame / 32] &= ~(1u << (frame % 32)); }

void mark_range_free(uint64_t base, uint64_t length) {
    uint64_t end = base + length;
    uint64_t start = (base + PAGE_SIZE - 1) & ~static_cast<uint64_t>(PAGE_SIZE - 1);
    end &= ~static_cast<uint64_t>(PAGE_SIZE - 1);
    if (start < 0x100000) start = 0x100000;  // keep low 1 MB permanently reserved
    uint64_t limit = static_cast<uint64_t>(MAX_FRAMES) * PAGE_SIZE;
    if (end > limit) end = limit;
    for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
        uint32_t frame = static_cast<uint32_t>(addr >> 12);
        if (test_frame(frame)) {
            clear_frame(frame);
            used_count--;
        }
        if (frame + 1 > managed_frames) managed_frames = frame + 1;
    }
}

void mark_range_used(uint32_t start_addr, uint32_t end_addr) {
    uint32_t first = start_addr >> 12;
    uint32_t last = (end_addr + PAGE_SIZE - 1) >> 12;
    if (last > MAX_FRAMES) last = MAX_FRAMES;
    for (uint32_t frame = first; frame < last; frame++) {
        if (!test_frame(frame)) {
            set_frame(frame);
            used_count++;
        }
    }
}
}  // namespace

void pmm_init(uint32_t kernel_heap_end) {
    const BootInfo* info = boot_info();
    if (info->magic != BOOT_MAGIC) panic("PMM: missing boot info");

    memset(bitmap, 0xFF, sizeof(bitmap));
    managed_frames = 0;
    used_count = MAX_FRAMES;

    uint32_t count = info->count > 32 ? 32 : info->count;
    for (uint32_t i = 0; i < count; i++) {
        const E820Entry& entry = info->entries[i];
        if (entry.type == E820_USABLE) mark_range_free(entry.base, entry.length);
    }

    // Account only for frames up to managed_frames, and reserve kernel + heap.
    used_count = 0;
    for (uint32_t f = 0; f < managed_frames; f++) {
        if (test_frame(f)) used_count++;
    }
    mark_range_used(0, kernel_heap_end);
}

uint32_t pmm_alloc() {
    InterruptLock lock;
    for (uint32_t word = 0; word < (managed_frames + 31) / 32; word++) {
        if (bitmap[word] == 0xFFFFFFFFu) continue;
        for (uint32_t bit = 0; bit < 32; bit++) {
            uint32_t frame = word * 32 + bit;
            if (frame >= managed_frames) return 0;
            if (!test_frame(frame)) {
                set_frame(frame);
                used_count++;
                return frame * PAGE_SIZE;
            }
        }
    }
    return 0;
}

void pmm_free(uint32_t phys) {
    InterruptLock lock;
    if (phys == 0 || (phys & (PAGE_SIZE - 1))) panic("pmm_free: unaligned address");
    uint32_t frame = phys >> 12;
    if (frame >= managed_frames) panic("pmm_free: out of range");
    if (!test_frame(frame)) panic("pmm_free: double free");
    clear_frame(frame);
    used_count--;
}

PmmStats pmm_stats() {
    InterruptLock lock;
    return {managed_frames, used_count, managed_frames - used_count};
}
