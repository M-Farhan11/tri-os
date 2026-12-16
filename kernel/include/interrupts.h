// Interrupt descriptor table, interrupt controller and dispatch.
#pragma once
#include <stdint.h>

// Stack contents built by kernel/arch/interrupts.asm, lowest address first.
struct InterruptFrame {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_at_pushad, ebx, edx, ecx, eax;  // pushad
    uint32_t vector, error_code;                                // stub
    uint32_t eip, cs, eflags;                                   // CPU
    uint32_t user_esp, user_ss;                                 // CPU (valid when (cs & 3) == 3)
};

using IrqHandler = void (*)();

void interrupts_init();
void irq_install(int irq, IrqHandler handler);  // also unmasks the line
