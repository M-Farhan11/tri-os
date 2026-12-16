// Programmable interval timer (IRQ 0).
#pragma once
#include <stdint.h>

constexpr uint32_t TIMER_HZ = 100;

void timer_init();
uint32_t timer_ticks();
uint32_t timer_seconds();
