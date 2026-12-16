// C++ entry point, called by kernel/arch/entry.asm.
#include "bootinfo.h"
#include "console.h"
#include "serial.h"
#include "vga.h"

extern "C" void kernel_main() {
    serial_init();
    vga_init();

    vga_set_color(Color::LightCyan, Color::Black);
    kprintf("TriOS kernel\n");
    vga_set_color(Color::LightGray, Color::Black);

    const BootInfo* info = boot_info();
    if (info->magic != BOOT_MAGIC) {
        kprintf("Error: boot information is missing\n");
        return;
    }
    kprintf("Boot OK: %u memory regions reported by the BIOS\n", info->count);
}
