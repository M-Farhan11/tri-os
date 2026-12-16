// C++ entry point, called by kernel/arch/entry.asm.
#include "asmlib.h"
#include "ata.h"
#include "auth.h"
#include "bootinfo.h"
#include "console.h"
#include "cpu.h"
#include "desktop.h"
#include "heap.h"
#include "integrity.h"
#include "interrupts.h"
#include "keyboard.h"
#include "klog.h"
#include "net.h"
#include "pmm.h"
#include "ports.h"
#include "ramfs.h"
#include "rtc.h"
#include "serial.h"
#include "shell.h"
#include "task.h"
#include "timer.h"
#include "version.h"
#include "vga.h"
#include "vmm.h"

namespace {
uint32_t fw_read_be32() {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = (v << 8) | inb(0x511);
    return v;
}

uint16_t fw_read_be16() {
    uint16_t hi = inb(0x511);
    return static_cast<uint16_t>((hi << 8) | inb(0x511));
}

bool fw_cfg_is_cli() {
    outw(0x510, 0x0000);
    if (inb(0x511) != 'Q' || inb(0x511) != 'E' || inb(0x511) != 'M' || inb(0x511) != 'U') return false;
    outw(0x510, 0x0019);
    uint32_t count = fw_read_be32();
    if (count > 64) count = 64;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t sz = fw_read_be32();
        uint16_t sel = fw_read_be16();
        (void)fw_read_be16();
        char name[56];
        for (int j = 0; j < 56; j++) name[j] = static_cast<char>(inb(0x511));
        name[55] = '\0';
        if (strcmp(name, "opt/trios") == 0) {
            outw(0x510, sel);
            char val[16];
            uint32_t n = sz < 15 ? sz : 15;
            for (uint32_t j = 0; j < n; j++) val[j] = static_cast<char>(inb(0x511));
            val[n] = '\0';
            return strcmp(val, "cli") == 0;
        }
    }
    return false;
}
}  // namespace

extern "C" void kernel_main() {
    gdt_init();
    serial_init();
    vga_init();
    interrupts_init();
    timer_init();
    keyboard_init();
    klog("arch", "GDT, TSS, IDT, PIC, PIT 100Hz and PS/2 keyboard ready");

    vga_set_color(Color::LightCyan, Color::Black);
    kprintf("TriOS " TRIOS_VERSION " - 32-bit kernel in Assembly and C++\n");
    vga_set_color(Color::LightGray, Color::Black);

    const BootInfo* info = boot_info();
    if (info->magic != BOOT_MAGIC) {
        kprintf("Error: boot information is missing\n");
        return;
    }
    uint64_t usable_bytes = 0;
    uint32_t count = info->count > 32 ? 32 : info->count;
    for (uint32_t i = 0; i < count; i++) {
        if (info->entries[i].type == E820_USABLE) usable_bytes += info->entries[i].length;
    }
    uint32_t usable_mb = static_cast<uint32_t>(usable_bytes >> 20);
    kprintf("Boot OK: %u memory regions reported by the BIOS (%u MB usable)\n", info->count, usable_mb);
    kprintf("Type 'help' to list the commands.\n");

    heap_init();
    pmm_init(heap_end());
    vmm_init(pmm_stats().total_frames * PAGE_SIZE);
    klog("mm", "Heap, PMM bitmap and 32-bit paging (CR0.PG) enabled");

    // GUI boot: the framebuffer needs paging, so the splash starts here and reports every later stage.
    bool gui = !fw_cfg_is_cli();
    if (gui && boot_splash_begin()) {
        boot_splash_step("CPU tables: GDT, TSS, IDT, PIC, PIT");
        boot_splash_done(true);
        boot_splash_step("Memory: heap, frame bitmap, paging");
        boot_splash_done(true);
    }
    boot_splash_step("Primary IDE disk (ATA PIO)");
    ata_init();
    klog("ata", ata_ready() ? "Primary IDE PIO ready" : "No ATA disk detected");
    boot_splash_done(ata_ready());
    boot_splash_step("Real-time clock (CMOS)");
    rtc_init();
    boot_splash_done(true);
    boot_splash_step("Filesystem: TRFS v2");
    fs_init();
    klog("fs", fs_persistent() ? "TRFS mounted from disk" : "RAMFS initialized");
    boot_splash_done(fs_persistent());
    boot_splash_step("Accounts, PBKDF2 store, audit log");
    auth_init();
    boot_splash_done(true);
    // After fs/auth: a mismatch is written to system/audit.log.
    boot_splash_step("Measured boot: manifest SHA-256");
    integrity_boot();
    boot_splash_done(integrity_last().manifest && integrity_last().boot_ok && integrity_last().kernel_ok);
    klog("sec", integrity_last().kernel_ok ? "Kernel and bootloader match build manifest" : "Integrity manifest mismatch or missing");
    boot_splash_step("Network: e1000, DHCP lease");
    net_init();
    klog("net", net_stats().nic_ready ? "e1000 NIC initialized" : "No NIC attached");
    boot_splash_done(net_stats().dhcp_ok);
    boot_splash_step("Scheduler and Ring-3 syscalls");
    task_init();
    klog("task", "Preemptive scheduler and Ring-3 syscalls ready");
    cpu_enable_interrupts();
    boot_splash_done(true);
    if (gui) {
        boot_splash_step("Starting desktop");
        boot_splash_done(true);
        boot_splash_end();
        klog("gui", "Launching graphical desktop environment");
        desktop_run();
    }
    shell_run();
}
