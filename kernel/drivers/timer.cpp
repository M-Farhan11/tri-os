#include "timer.h"
#include "interrupts.h"
#include "ports.h"
#include "task.h"

namespace {
constexpr uint32_t PIT_FREQUENCY = 1193182;  // fixed input clock in Hz

// volatile: changed by the interrupt handler behind the compiler's back.
volatile uint32_t ticks;

void on_tick() {
    ticks = ticks + 1;
    task_on_tick();  // may continue in another task; must stay last
}
}  // namespace

void timer_init() {
    uint32_t divisor = PIT_FREQUENCY / TIMER_HZ;
    outb(0x43, 0x36);  // channel 0, low then high byte, square wave
    outb(0x40, static_cast<uint8_t>(divisor & 0xFF));
    outb(0x40, static_cast<uint8_t>(divisor >> 8));
    irq_install(0, on_tick);
}

uint32_t timer_ticks() { return ticks; }
uint32_t timer_seconds() { return ticks / TIMER_HZ; }
