// CPU control, implemented in kernel/arch/cpu.asm and gdt.asm.
#pragma once

extern "C" {
void gdt_init();
void cpu_enable_interrupts();
void cpu_disable_interrupts();
void cpu_wait();  // enable interrupts and sleep until one arrives
[[noreturn]] void cpu_halt();
void cpu_divide_by_zero();
}
