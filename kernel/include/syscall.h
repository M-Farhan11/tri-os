// System call numbers (INT 0x80, EAX = number, EBX/ECX/EDX = args).
#pragma once
#include <stdint.h>
#include "interrupts.h"

constexpr uint32_t SYS_WRITE     = 1;
constexpr uint32_t SYS_SLEEP     = 2;
constexpr uint32_t SYS_EXIT      = 3;
constexpr uint32_t SYS_GETPID    = 4;
constexpr uint32_t SYS_TICKS     = 5;
constexpr uint32_t SYS_READ_FILE = 6;
constexpr uint32_t SYS_TIME      = 7;

void syscall_dispatch(InterruptFrame* frame);
