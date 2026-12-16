#include "klog.h"
#include "cpu.h"
#include "timer.h"

namespace {
KlogEntry entries[KLOG_MAX_ENTRIES];
int total = 0;

void append_text(char* dest, int& pos, int limit, const char* src) {
    while (*src && pos < limit - 1) dest[pos++] = *src++;
}
}  // namespace

void klog(const char* subsystem, const char* message) {
    InterruptLock lock;
    KlogEntry& slot = entries[total % KLOG_MAX_ENTRIES];
    slot.tick = timer_ticks();
    int pos = 0;
    if (subsystem) {
        append_text(slot.text, pos, KLOG_MSG_SIZE, subsystem);
        append_text(slot.text, pos, KLOG_MSG_SIZE, ": ");
    }
    if (message) append_text(slot.text, pos, KLOG_MSG_SIZE, message);
    slot.text[pos] = '\0';
    total++;
}

int klog_count() {
    InterruptLock lock;
    return total < KLOG_MAX_ENTRIES ? total : KLOG_MAX_ENTRIES;
}

const KlogEntry* klog_entry(int index) {
    InterruptLock lock;
    int count = total < KLOG_MAX_ENTRIES ? total : KLOG_MAX_ENTRIES;
    if (index < 0 || index >= count) return nullptr;
    int first = total > KLOG_MAX_ENTRIES ? total - KLOG_MAX_ENTRIES : 0;
    return &entries[(first + index) % KLOG_MAX_ENTRIES];
}
