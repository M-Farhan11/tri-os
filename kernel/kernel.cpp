// C++ entry point, called by kernel/arch/entry.asm.
#include "bootinfo.h"
#include "console.h"
#include "cpu.h"
#include "interrupts.h"
#include "keyboard.h"
#include "serial.h"
#include "timer.h"
#include "vga.h"

extern "C" void kernel_main() {
    gdt_init();
    serial_init();
    vga_init();
    interrupts_init();
    timer_init();
    keyboard_init();

    vga_set_color(Color::LightCyan, Color::Black);
    kprintf("TriOS kernel\n");
    vga_set_color(Color::LightGray, Color::Black);

    const BootInfo* info = boot_info();
    if (info->magic != BOOT_MAGIC) {
        kprintf("Error: boot information is missing\n");
        return;
    }
    kprintf("Boot OK: %u memory regions reported by the BIOS\n", info->count);

    cpu_enable_interrupts();
    for (;;) {  // echo keys until the shell arrives in milestone 4
        int key = keyboard_read();
        if (key < 0x80) console_putc(static_cast<char>(key));
    }
}
