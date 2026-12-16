// Memory commands.
#include "asmlib.h"
#include "bootinfo.h"
#include "console.h"
#include "cpu.h"
#include "heap.h"
#include "parse.h"
#include "pmm.h"
#include "shell.h"
#include "vmm.h"

namespace {
void cmd_mem(const Args&) {
    HeapStats s = heap_stats();
    kprintf("Heap at 0x%08x, %u KB\n", s.start, s.total / 1024);
    kprintf("Used: %u bytes in %u blocks\n", s.used, s.used_blocks);
    kprintf("Free: %u bytes in %u blocks, largest %u\n", s.free, s.free_blocks, s.largest_free);
    PmmStats p = pmm_stats();
    kprintf("Physical: %u / %u pages free (%u KB), CR3=0x%08x\n",
            p.free_frames, p.total_frames, p.free_frames * 4, cpu_read_cr3());

    const BootInfo* info = boot_info();
    kprintf("BIOS memory map:\n");
    uint32_t count = info->count > 32 ? 32 : info->count;
    for (uint32_t i = 0; i < count; i++) {
        const E820Entry& entry = info->entries[i];
        kprintf("  base %08x%08x  length %08x%08x  %s\n",
                static_cast<uint32_t>(entry.base >> 32), static_cast<uint32_t>(entry.base),
                static_cast<uint32_t>(entry.length >> 32), static_cast<uint32_t>(entry.length),
                entry.type == E820_USABLE ? "usable" : "reserved");
    }
}

void cmd_hexdump(const Args& args) {
    constexpr uint32_t MAX_BYTES = 256;  // 16 lines, fits on one screen
    uint32_t address, count = 64;
    if (!parse_u32(args.values[1], address) || (args.count > 2 && !parse_u32(args.values[2], count))) {
        kprintf("Not a number. Example: hexdump 0x7c00 64\n");
        return;
    }
    if (count == 0 || count > MAX_BYTES) {
        kprintf("The count must be 1 to %u.\n", MAX_BYTES);
        return;
    }
    if (count - 1 > 0xFFFFFFFFu - address) {
        kprintf("The range goes past the end of memory.\n");
        return;
    }
    if (!vmm_is_mapped(address) || !vmm_is_mapped(address + count - 1)) {
        kprintf("Address 0x%08x is not mapped.\n", address);
        return;
    }
    const volatile uint8_t* memory = reinterpret_cast<const volatile uint8_t*>(address);
    for (uint32_t line = 0; line < count; line += 16) {
        uint8_t bytes[16];
        uint32_t length = count - line < 16 ? count - line : 16;
        for (uint32_t i = 0; i < length; i++) bytes[i] = memory[line + i];

        kprintf("%08x ", address + line);
        for (uint32_t i = 0; i < 16; i++) {
            if (i < length) kprintf(" %02x", bytes[i]);
            else kprintf("   ");
        }
        kprintf("  ");
        for (uint32_t i = 0; i < length; i++) {
            console_putc(bytes[i] >= ' ' && bytes[i] < 0x7F ? static_cast<char>(bytes[i]) : '.');
        }
        kprintf("\n");
    }
}

bool report(const char* name, bool passed) {
    kprintf("  %-34s %s\n", name, passed ? "ok" : "FAILED");
    return passed;
}

void cmd_memtest(const Args&) {
    constexpr int COUNT = 32;
    uint8_t* blocks[COUNT];
    HeapStats before = heap_stats();
    bool ok = true;

    bool allocated = true, aligned = true;
    for (int i = 0; i < COUNT; i++) {
        uint32_t size = static_cast<uint32_t>(i * 37 + 1);
        blocks[i] = static_cast<uint8_t*>(kmalloc(size));
        if (!blocks[i]) {
            allocated = false;
            continue;
        }
        if (reinterpret_cast<uint32_t>(blocks[i]) % 16) aligned = false;
        memset(blocks[i], i, size);
    }
    ok &= report("allocate 32 blocks", allocated);
    ok &= report("16-byte alignment", aligned);

    bool intact = true;  // overlapping blocks would overwrite each other's pattern
    for (int i = 0; i < COUNT; i++) {
        for (int j = 0; blocks[i] && j < i * 37 + 1; j++) intact &= blocks[i][j] == i;
    }
    ok &= report("blocks do not overlap", intact);

    uint8_t* hole = blocks[10];  // free one in the middle: same size must reuse it
    kfree(hole);
    blocks[10] = static_cast<uint8_t*>(kmalloc(10 * 37 + 1));
    ok &= report("freed memory is reused", blocks[10] == hole);

    for (int i = 0; i < COUNT; i += 2) kfree(blocks[i]);  // odd-even order forces
    for (int i = 1; i < COUNT; i += 2) kfree(blocks[i]);  // merging on both sides
    HeapStats after = heap_stats();
    ok &= report("free blocks merge back",
                 after.free == before.free && after.free_blocks == before.free_blocks);
    ok &= report("oversized request is refused", kmalloc(0xFFFFFFFF) == nullptr && kmalloc(before.total) == nullptr);

    kprintf("%s\n", ok ? "Memory test passed" : "Memory test FAILED");
}

void cmd_pages(const Args& args) {
    if (args.count == 1) {
        PmmStats p = pmm_stats();
        kprintf("Paging active: CR3=0x%08x, %u/%u frames free\n",
                cpu_read_cr3(), p.free_frames, p.total_frames);
        return;
    }
    uint32_t vaddr;
    if (!parse_u32(args.values[1], vaddr)) {
        kprintf("Not an address. Example: pages 0x100000\n");
        return;
    }
    if (vmm_is_mapped(vaddr)) kprintf("0x%08x -> phys 0x%08x (mapped)\n", vaddr, vmm_resolve(vaddr));
    else kprintf("0x%08x -> unmapped\n", vaddr);
}

const Command commands[] = {
    {"mem", "mem", "Show heap usage, physical pages and the BIOS memory map", 0, cmd_mem},
    {"pages", "pages [vaddr]", "Inspect paging status or translate a virtual address", 0, cmd_pages},
    {"hexdump", "hexdump <address> [count]", "Show raw memory, up to 256 bytes", 1, cmd_hexdump},
    {"memtest", "memtest", "Test the heap allocator", 0, cmd_memtest},
};
}  // namespace

const CommandGroup memory_commands = {"Memory", commands, sizeof(commands) / sizeof(commands[0])};
