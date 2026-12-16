// Structured kernel diagnostic log ring buffer (viewable via 'dmesg').
#pragma once
#include <stdint.h>

constexpr int KLOG_MAX_ENTRIES = 32;
constexpr int KLOG_MSG_SIZE = 72;

struct KlogEntry {
    uint32_t tick;
    char text[KLOG_MSG_SIZE];
};

void klog(const char* subsystem, const char* message);
int klog_count();
const KlogEntry* klog_entry(int index);  // 0 = oldest retained
