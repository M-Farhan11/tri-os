// C++ entry point, called by kernel/arch/entry.asm.
#include "bootinfo.h"
#include "console.h"
#include "cpu.h"
#include "heap.h"
#include "interrupts.h"
#include "keyboard.h"
#include "ramfs.h"
#include "serial.h"
#include "shell.h"
#include "task.h"
#include "timer.h"
#include "version.h"
#include "vga.h"

extern "C" void kernel_main() {
    gdt_init();
    serial_init();
    vga_init();
    interrupts_init();
    timer_init();
    keyboard_init();

    vga_set_color(Color::LightCyan, Color::Black);
    kprintf("TriOS " TRIOS_VERSION " - 32-bit kernel in Assembly and C++\n");
    vga_set_color(Color::LightGray, Color::Black);

    const BootInfo* info = boot_info();
    if (info->magic != BOOT_MAGIC) {
        kprintf("Error: boot information is missing\n");
        return;
    }
    kprintf("Boot OK: %u memory regions reported by the BIOS\n", info->count);
    kprintf("Type 'help' to list the commands.\n");

    heap_init();
    fs_init();
    task_init();
    cpu_enable_interrupts();
    shell_run();
}
