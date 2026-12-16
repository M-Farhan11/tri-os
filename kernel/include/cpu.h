// CPU control, implemented in kernel/arch/cpu.asm and gdt.asm.
#pragma once
#include <stdint.h>

extern "C" {
void gdt_init();
void tss_set_stack(uint32_t esp0);
void cpu_enable_interrupts();
void cpu_disable_interrupts();
uint32_t cpu_lock();               // disable interrupts, return the old EFLAGS
void cpu_unlock(uint32_t eflags);  // restore them
void cpu_wait();  // enable interrupts and sleep until one arrives
[[noreturn]] void cpu_halt();
void cpu_divide_by_zero();
uint32_t cpu_read_cr2();
uint32_t cpu_read_cr3();
}

// Keeps interrupts off until the end of the enclosing block. Without the timer
// interrupt no other task can run, so shared data is never seen half changed.
class InterruptLock {
public:
    InterruptLock() : eflags(cpu_lock()) {}
    ~InterruptLock() { cpu_unlock(eflags); }
    InterruptLock(const InterruptLock&) = delete;
    InterruptLock& operator=(const InterruptLock&) = delete;

private:
    uint32_t eflags;
};
