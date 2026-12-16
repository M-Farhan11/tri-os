// System integrity service: measured boot against the build manifest, runtime kernel code check,
// and file integrity monitoring (FIM) of protected files. See SECURITY.md for the threat model.
#pragma once
#include <stdint.h>
#include "rtc.h"

constexpr uint32_t MANIFEST_LBA = 1000;  // written by tools/manifest.py, between kernel and TRFS

struct IntegrityReport {
    bool manifest;    // build manifest found on disk
    bool boot_ok;     // stage 1 + stage 2 sectors on disk match the manifest
    bool kernel_ok;   // kernel code + read-only data in memory match the manifest
    bool runtime_ok;  // the same region still matches its boot-time measurement
    DateTime when;
};

struct FimReport {
    bool has_baseline;
    int checked, modified, created, deleted;
    char findings[8][56];  // "MODIFIED system/users.db"
    int finding_count;
    DateTime when;
};

void integrity_boot();                 // measure once at boot (after ata_init)
const IntegrityReport& integrity_verify();  // re-check the running kernel now
const IntegrityReport& integrity_last();
bool fim_baseline();                   // admin: record hashes of protected files (system/, apps/)
const FimReport& fim_scan();           // compare against the baseline; logs FIM_VIOLATION events
const FimReport& fim_last();
