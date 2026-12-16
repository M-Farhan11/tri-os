#include "syscall.h"
#include "console.h"
#include "task.h"
#include "timer.h"
#include "vmm.h"

namespace {
constexpr uint32_t MAX_WRITE_BYTES = 256;
constexpr uint32_t MAX_SLEEP_TICKS = 60 * TIMER_HZ;  // prevent 32-bit wraparound sleep DoS
}

void syscall_dispatch(InterruptFrame* frame) {
    switch (frame->eax) {
        case SYS_WRITE: {
            uint32_t addr = frame->ebx;
            uint32_t len = frame->ecx;
            if (len > MAX_WRITE_BYTES) len = MAX_WRITE_BYTES;
            if (len == 0) {
                frame->eax = 0;
                return;
            }
            if (!vmm_is_user_accessible(addr, len)) {
                frame->eax = 0xFFFFFFFFu;
                return;
            }
            const char* text = reinterpret_cast<const char*>(addr);
            for (uint32_t i = 0; i < len; i++) console_putc(text[i]);
            frame->eax = len;
            return;
        }
        case SYS_SLEEP: {
            uint32_t ticks = frame->ebx > MAX_SLEEP_TICKS ? MAX_SLEEP_TICKS : frame->ebx;
            if (ticks > 0) task_sleep(ticks);
            frame->eax = 0;
            return;
        }
        case SYS_EXIT:
            task_exit_current();
            return;
        case SYS_GETPID:
            frame->eax = static_cast<uint32_t>(task_current());
            return;
        case SYS_TICKS:
            frame->eax = timer_ticks();
            return;
        default:
            frame->eax = 0xFFFFFFFFu;
            return;
    }
}
