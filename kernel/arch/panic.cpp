#include "panic.h"
#include <stdint.h>
#include "console.h"
#include "cpu.h"
#include "vga.h"

extern "C" {
uintptr_t __stack_chk_guard = 0x005A4E3Cu;  // NUL high byte hardens against C-string stack overflows

[[noreturn]] void __stack_chk_fail() {
    panic("Stack buffer overflow", nullptr);
    for (;;) cpu_halt();
}
}

void panic(const char* reason, const InterruptFrame* frame) {
    cpu_disable_interrupts();
    vga_set_color(Color::White, Color::Red);
    kprintf("\n*** KERNEL PANIC: %s ***\n", reason);
    if (frame) {
        // On privilege transition the CPU pushed user_esp; in ring 0 the
        // interrupted stack began right above EFLAGS.
        uint32_t esp = (frame->cs & 3) ? frame->user_esp
                                       : reinterpret_cast<uint32_t>(&frame->eflags + 1);
        kprintf("vector=%u error=%08x eip=%08x cs=%04x eflags=%08x\n",
                frame->vector, frame->error_code, frame->eip, frame->cs, frame->eflags);
        kprintf("eax=%08x ebx=%08x ecx=%08x edx=%08x\n", frame->eax, frame->ebx, frame->ecx, frame->edx);
        kprintf("esi=%08x edi=%08x ebp=%08x esp=%08x\n", frame->esi, frame->edi, frame->ebp, esp);
        if (frame->vector == 14) {
            uint32_t cr2 = cpu_read_cr2();
            kprintf("cr2=%08x (%s, %s, %s)\n", cr2,
                    (frame->error_code & 1) ? "protection" : "not-present",
                    (frame->error_code & 2) ? "write" : "read",
                    (frame->error_code & 4) ? "user" : "kernel");
        }
    }
    kprintf("System halted.\n");
    cpu_halt();
}
