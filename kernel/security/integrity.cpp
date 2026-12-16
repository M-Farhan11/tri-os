// Measured boot + runtime kernel self-check + file integrity monitoring.
// Limits (also in SECURITY.md): the manifest is unsigned, so it proves the image matches what the
// build produced, not who built it; real signing needs protected key storage (no TPM here).
#include "integrity.h"
#include "asmlib.h"
#include "ata.h"
#include "auth.h"
#include "kstat.h"
#include "ramfs.h"
#include "sha256.h"

extern "C" char __data_start[];

namespace {
constexpr uint32_t KERNEL_BASE = 0x100000;
constexpr char FIM_DB[] = "system/fim.db";

struct Manifest {  // must match tools/manifest.py
    char magic[4];  // "TRMF"
    uint32_t version;
    uint32_t boot_sectors;
    uint32_t kernel_ro_len;
    uint8_t boot_hash[32];
    uint8_t kernel_hash[32];
};

struct FimEntry {
    char name[FS_MAX_NAME + 1];
    uint8_t hash[32];
};

IntegrityReport rep = {};
FimReport fim = {};
uint8_t boot_measure[32];
uint8_t sector[512];

uint32_t ro_len() { return reinterpret_cast<uint32_t>(__data_start) - KERNEL_BASE; }

void measure_kernel(uint8_t out[32]) {
    sha256(reinterpret_cast<const uint8_t*>(KERNEL_BASE), ro_len(), out);
}

// Protected scope: system files and installed apps, minus files that change by design.
bool protected_file(const File* f) {
    if (!f || f->is_dir) return false;
    if (strcmp(f->name, "system/audit.log") == 0 || strcmp(f->name, FIM_DB) == 0) return false;
    return memcmp(f->name, "system/", 7) == 0 || memcmp(f->name, "apps/", 5) == 0;
}

void hash_file(const File* f, uint8_t out[32]) {
    sha256(reinterpret_cast<const uint8_t*>(f->data ? f->data : ""), f->size, out);
}

void add_finding(const char* kind, const char* name) {
    if (fim.finding_count < 8) {
        int p = 0;
        char* d = fim.findings[fim.finding_count++];
        for (const char* s = kind; *s && p < 55; s++) d[p++] = *s;
        if (p < 55) d[p++] = ' ';
        for (const char* s = name; *s && p < 55; s++) d[p++] = *s;
        d[p] = '\0';
    }
    char detail[64]; int p = 0;
    for (const char* s = kind; *s && p < 63; s++) detail[p++] = *s;
    if (p < 63) detail[p++] = ' ';
    for (const char* s = name; *s && p < 63; s++) detail[p++] = *s;
    detail[p] = '\0';
    audit_log("FIM_VIOLATION", detail);
}
}  // namespace

void integrity_boot() {
    measure_kernel(boot_measure);
    rep = {};
    rep.when = rtc_now();
    rep.runtime_ok = true;
    if (!ata_ready() || !ata_read(MANIFEST_LBA, sector)) return;
    Manifest m;
    memcpy(&m, sector, sizeof(m));
    if (memcmp(m.magic, "TRMF", 4) != 0 || m.boot_sectors == 0 || m.boot_sectors > 16) return;
    rep.manifest = true;
    rep.kernel_ok = m.kernel_ro_len == ro_len() && ct_equal(boot_measure, m.kernel_hash, 32);

    static uint8_t boot[16 * 512];
    bool read_ok = true;
    for (uint32_t i = 0; i < m.boot_sectors && read_ok; i++) read_ok = ata_read(i, boot + i * 512);
    uint8_t h[32];
    sha256(boot, m.boot_sectors * 512, h);
    rep.boot_ok = read_ok && ct_equal(h, m.boot_hash, 32);
    if (!rep.kernel_ok || !rep.boot_ok) audit_log("INTEGRITY_ALERT", rep.boot_ok ? "kernel image mismatch" : "bootloader mismatch");
}

const IntegrityReport& integrity_verify() {
    uint8_t now[32];
    measure_kernel(now);
    rep.runtime_ok = ct_equal(now, boot_measure, 32);
    rep.when = rtc_now();
    if (!rep.runtime_ok) audit_log("INTEGRITY_ALERT", "kernel code changed since boot");
    return rep;
}

const IntegrityReport& integrity_last() { return rep; }

bool fim_baseline() {
    if (!auth_is_admin()) return false;
    static FimEntry db[FS_MAX_FILES];
    int n = 0;
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        const File* f = fs_slot(static_cast<int>(i));
        if (!protected_file(f)) continue;
        memcpy(db[n].name, f->name, sizeof(db[n].name));
        hash_file(f, db[n].hash);
        n++;
    }
    fs_mkdir("system");
    if (fs_write_as(FIM_DB, reinterpret_cast<const char*>(db), static_cast<uint32_t>(n) * sizeof(FimEntry), 0,
                    FS_MODE_PRIVATE) != FsStatus::Ok)
        return false;
    audit_log("FIM_BASELINE", "protected files recorded");
    fim = {};
    fim.has_baseline = true;
    fim.checked = n;
    fim.when = rtc_now();
    kstats.fim_violations = 0;
    return true;
}

const FimReport& fim_scan() {
    fim = {};
    fim.when = rtc_now();
    const File* dbf = fs_find(FIM_DB);
    if (!dbf) return fim;
    fim.has_baseline = true;  // an empty database is a valid baseline: nothing was protected yet
    const FimEntry* db = reinterpret_cast<const FimEntry*>(dbf->data);
    int n = dbf->data ? static_cast<int>(dbf->size / sizeof(FimEntry)) : 0;
    for (int i = 0; i < n; i++) {
        const File* f = fs_find(db[i].name);
        fim.checked++;
        if (!f) { fim.deleted++; add_finding("DELETED", db[i].name); continue; }
        uint8_t h[32];
        hash_file(f, h);
        if (!ct_equal(h, db[i].hash, 32)) { fim.modified++; add_finding("MODIFIED", db[i].name); }
    }
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        const File* f = fs_slot(static_cast<int>(i));
        if (!protected_file(f)) continue;
        bool known = false;
        for (int j = 0; j < n && !known; j++) known = strcmp(db[j].name, f->name) == 0;
        if (!known) { fim.created++; add_finding("CREATED", f->name); }
    }
    kstats.fim_violations = static_cast<uint32_t>(fim.modified + fim.created + fim.deleted);
    return fim;
}

const FimReport& fim_last() { return fim; }
