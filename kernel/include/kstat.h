// Kernel counters for System Diagnostics / Security Center. Every value is incremented at the place
// the event really happens (IRQ dispatch, scheduler, ATA driver, ACL check, auth, firewall); nothing
// is estimated. 32-bit counters wrap after ~497 days of 100 Hz ticks, far beyond a QEMU session.
#pragma once
#include <stdint.h>

struct KStats {
    uint32_t irq[16];           // hardware interrupts per IRQ line (spurious ones excluded)
    uint32_t spurious;
    uint32_t user_faults;       // CPU exceptions raised by Ring-3 tasks (task killed, kernel survived)
    uint32_t syscalls;
    uint32_t ctx_switches;
    uint32_t ticks, idle_ticks; // idle = timer tick arrived while the CPU was halted in cpu_wait()
    volatile bool idle;
    uint32_t ata_reads, ata_writes, ata_errors;
    uint32_t acl_denials;
    uint32_t login_ok, login_fail;
    uint32_t fw_blocked;        // packets dropped by firewall rules
    uint32_t fim_violations;    // last file-integrity scan result
    uint32_t alex_actions;
};

inline KStats kstats = {};

// Halt until the next interrupt, counting the wait as idle CPU time.
inline void kstat_idle_wait(void (*wait)()) {
    kstats.idle = true;
    wait();
    kstats.idle = false;
}
