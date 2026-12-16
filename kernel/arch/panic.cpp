#include "panic.h"
#include "console.h"
#include "cpu.h"
#include "vga.h"

void panic(const char* reason, const InterruptFrame* frame) {
    cpu_disable_interrupts();
    vga_set_color(Color::White, Color::Red);
    kprintf("\n*** KERNEL PANIC: %s ***\n", reason);
    if (frame) {
        // The CPU pushed no ESP (no privilege change), but the interrupted
        // code's stack began right above EFLAGS.
        uint32_t esp = reinterpret_cast<uint32_t>(&frame->eflags + 1);
        kprintf("vector=%u error=%08x eip=%08x cs=%04x eflags=%08x\n",
                frame->vector, frame->error_code, frame->eip, frame->cs, frame->eflags);
        kprintf("eax=%08x ebx=%08x ecx=%08x edx=%08x\n", frame->eax, frame->ebx, frame->ecx, frame->edx);
        kprintf("esi=%08x edi=%08x ebp=%08x esp=%08x\n", frame->esi, frame->edi, frame->ebp, esp);
    }
    kprintf("System halted.\n");
    cpu_halt();
}
