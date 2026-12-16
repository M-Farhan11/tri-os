#include "syscall.h"
#include "asmlib.h"
#include "console.h"
#include "ramfs.h"
#include "rtc.h"
#include "task.h"
#include "timer.h"
#include "vmm.h"

namespace {
constexpr uint32_t MAX_WRITE_BYTES = 256;
constexpr uint32_t MAX_READ_BYTES  = 4096;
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
        case SYS_READ_FILE: {
            uint32_t path_addr = frame->ebx;
            uint32_t buf_addr = frame->ecx;
            uint32_t max_len = frame->edx;
            if (max_len > MAX_READ_BYTES) max_len = MAX_READ_BYTES;
            if (!vmm_is_user_accessible(path_addr, FS_MAX_NAME + 1) ||
                (max_len > 0 && !vmm_is_user_accessible(buf_addr, max_len))) {
                frame->eax = 0xFFFFFFFFu;
                return;
            }
            char path[FS_MAX_NAME + 1];
            const char* upath = reinterpret_cast<const char*>(path_addr);
            uint32_t i = 0;
            for (; i < FS_MAX_NAME && upath[i]; i++) path[i] = upath[i];
            path[i] = '\0';
            const File* f = fs_find(path);
            if (!f || f->is_dir || !fs_can_read(f)) {
                frame->eax = 0xFFFFFFFFu;
                return;
            }
            uint32_t n = f->size < max_len ? f->size : max_len;
            if (n > 0 && f->data) memcpy(reinterpret_cast<void*>(buf_addr), f->data, n);
            frame->eax = n;
            return;
        }
        case SYS_TIME: {
            DateTime dt = rtc_now();
            frame->eax = (static_cast<uint32_t>(dt.hour) << 16) |
                         (static_cast<uint32_t>(dt.minute) << 8) | dt.second;
            return;
        }
        default:
            frame->eax = 0xFFFFFFFFu;
            return;
    }
}
