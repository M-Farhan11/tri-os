// Fatal error screen.
#pragma once
#include "interrupts.h"

[[noreturn]] void panic(const char* reason, const InterruptFrame* frame = nullptr);
