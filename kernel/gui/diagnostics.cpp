// System Diagnostics: live graphs, process explorer, hardware inventory, storage, network, kernel
// counters, security timeline and an exportable report. Every number comes from a kernel structure
// or counter (kstat.h, pmm, heap, task table, PCI config space, CPUID, ATA, e1000, audit.log);
// metrics the virtual hardware cannot provide are labelled "N/A", never shown as zero.
#include "desktop.h"
#include "asmlib.h"
#include "ata.h"
#include "auth.h"
#include "cpu.h"
#include "heap.h"
#include "keyboard.h"
#include "kstat.h"
#include "net.h"
#include "pci.h"
#include "pmm.h"
#include "firewall.h"
#include "integrity.h"
#include "rtc.h"
#include "ramfs.h"
#include "shell.h"
#include "task.h"
#include "timer.h"
#include "ui.h"

extern "C" char __kernel_end[];

namespace {
constexpr int HIST = 60;  // bounded history: 60 samples
const char* const TABS[8] = {"Overview", "Processes", "Hardware", "Storage", "Network", "Kernel", "Security",
                             "Report"};
const uint32_t INTERVALS[3] = {100, 200, 500};  // refresh: 1 s, 2 s, 5 s

struct Sample { uint8_t cpu, mem; uint16_t disk, net; };

struct DiagState {
    int tab, interval_idx, selected, sec_scroll;
    Sample hist[HIST];
    int head, filled;
    uint32_t last_tick, last_idle, last_ata, last_pkts;
    uint64_t last_tsc;
    uint32_t mhz;  // measured TSC rate over the last interval
    uint32_t task_prev[MAX_TASKS], task_pct[MAX_TASKS];
    char filter[24];
    char msg[64];
} dg = {};

const Sample& last_sample() { return dg.hist[(dg.head + HIST - 1) % HIST]; }

void line(char* out, int& p, int cap, const char* label, uint32_t v, const char* unit = "") {
    ui_fmt_s(out, p, cap, label); ui_fmt_u(out, p, cap, v); ui_fmt_s(out, p, cap, unit);
}

const char* state_name(TaskState s) {
    switch (s) {
        case TaskState::Ready: return "Running";
        case TaskState::Sleeping: return "Sleeping";
        case TaskState::Finished: return "Exited";
        case TaskState::Blocked: return "Blocked";
        default: return "Free";
    }
}

const char* pci_class(uint8_t c, uint8_t sub) {
    switch (c) {
        case 0x01: return sub == 0x01 ? "IDE controller" : "Storage controller";
        case 0x02: return "Network controller";
        case 0x03: return "Display adapter";
        case 0x06: return sub == 0x01 ? "ISA bridge" : sub == 0x00 ? "Host bridge" : "Bridge";
        default: return "Other device";
    }
}

void cpu_brand(char* out, int cap) {
    CpuidResult r = {};
    asm_cpuid(0x80000000u, &r);
    if (r.eax < 0x80000004u) {  // no brand string: fall back to the vendor id
        asm_cpuid(0, &r);
        uint32_t v[4] = {r.ebx, r.edx, r.ecx, 0};
        shell_copy(out, cap, reinterpret_cast<const char*>(v));
        return;
    }
    uint32_t b[13] = {};
    for (uint32_t i = 0; i < 3; i++) {
        asm_cpuid(0x80000002u + i, &r);
        b[i * 4] = r.eax; b[i * 4 + 1] = r.ebx; b[i * 4 + 2] = r.ecx; b[i * 4 + 3] = r.edx;
    }
    const char* s = reinterpret_cast<const char*>(b);
    while (*s == ' ') s++;
    shell_copy(out, cap, s);
}

void cpu_features(char* out, int cap) {
    CpuidResult r = {};
    asm_cpuid(1, &r);
    static const struct { int bit; const char* name; } F[] = {
        {0, "FPU"}, {4, "TSC"}, {5, "MSR"}, {6, "PAE"}, {9, "APIC"}, {15, "CMOV"}, {23, "MMX"}, {25, "SSE"}, {26, "SSE2"}};
    int p = 0;
    out[0] = '\0';
    for (const auto& f : F) if (r.edx & (1u << f.bit)) { ui_fmt_s(out, p, cap, f.name); ui_fmt_s(out, p, cap, " "); }
}

uint32_t task_mem_kb(const Task& t) {
    uint32_t kb = t.stack ? 4 : 0;
    if (t.ustack) kb += 4;
    return kb;
}

// Plain-text report shared by the Report tab and the `diag` shell command.
int build_report(char* out, int cap) {
    int p = 0;
    out[0] = '\0';
    char tmp[64];
    ui_fmt_s(out, p, cap, "TriOS System Diagnostics Report\n");
    line(out, p, cap, "Uptime: ", timer_ticks() / 100, " s\n");
    cpu_brand(tmp, sizeof(tmp));
    ui_fmt_s(out, p, cap, "CPU: "); ui_fmt_s(out, p, cap, tmp); ui_fmt_s(out, p, cap, " (1 core, no SMP)\n");
    if (dg.filled) line(out, p, cap, "CPU load: ", last_sample().cpu, "%\n");
    PmmStats pm = pmm_stats();
    line(out, p, cap, "RAM: ", pm.total_frames >> 8, " MB total, ");
    line(out, p, cap, "", pm.used_frames >> 8, " MB used, ");
    line(out, p, cap, "", pm.free_frames >> 8, " MB free\n");
    HeapStats hs = heap_stats();
    line(out, p, cap, "Kernel heap: ", hs.used / 1024, " KB used, ");
    line(out, p, cap, "", hs.free / 1024, " KB free\n");
    line(out, p, cap, "Kernel image: ", (reinterpret_cast<uint32_t>(__kernel_end) - 0x100000u) / 1024, " KB\n");
    line(out, p, cap, "Disk: ", fs_disk_used_sectors() / 2, " KB used of ");
    line(out, p, cap, "", fs_disk_total_sectors() / 2, " KB, ");
    line(out, p, cap, "", kstats.ata_reads, " reads, ");
    line(out, p, cap, "", kstats.ata_writes, " writes, ");
    line(out, p, cap, "", kstats.ata_errors, " errors\n");
    NetStats ns = net_stats();
    net_format_ipv4(ns.ip, tmp, sizeof(tmp));
    ui_fmt_s(out, p, cap, "Network: "); ui_fmt_s(out, p, cap, ns.nic_ready ? tmp : "no NIC");
    line(out, p, cap, ", tx ", ns.tx_packets, " pkts");
    line(out, p, cap, ", rx ", ns.rx_packets, " pkts\n");
    line(out, p, cap, "Context switches: ", kstats.ctx_switches, "\n");
    line(out, p, cap, "Syscalls: ", kstats.syscalls, "\n");
    line(out, p, cap, "IRQ0 timer: ", kstats.irq[0], ", ");
    line(out, p, cap, "IRQ1 kbd: ", kstats.irq[1], ", ");
    line(out, p, cap, "IRQ12 mouse: ", kstats.irq[12], "\n");
    line(out, p, cap, "User faults contained: ", kstats.user_faults, "\n");
    line(out, p, cap, "Logins ok/failed: ", kstats.login_ok, "/");
    line(out, p, cap, "", kstats.login_fail, "\n");
    line(out, p, cap, "ACL denials: ", kstats.acl_denials, "\n");
    line(out, p, cap, "Firewall drops: ", kstats.fw_blocked, "\n");
    ui_fmt_s(out, p, cap, "Tasks:\n");
    for (int i = 0; i < MAX_TASKS; i++) {
        const Task* t = task_slot(i);
        if (!t) continue;
        line(out, p, cap, "  ", static_cast<uint32_t>(i), " ");
        ui_fmt_s(out, p, cap, t->name); ui_fmt_s(out, p, cap, " ");
        ui_fmt_s(out, p, cap, state_name(t->state));
        line(out, p, cap, " pri ", t->priority ? t->priority : 1, "");
        line(out, p, cap, " ticks ", t->ticks_used, "\n");
    }
    return p;
}

void spark(int x, int y, int w, int h, int which, uint32_t col, uint32_t scale) {
    const Theme& t = gfx_theme();
    gfx_round_rect(x, y, w, h, 3, t.surface_alt, t.border);
    int bw = (w - 4) / HIST;
    if (bw < 1) bw = 1;
    for (int i = 0; i < dg.filled; i++) {
        const Sample& s = dg.hist[(dg.head + HIST - dg.filled + i) % HIST];
        uint32_t v = which == 0 ? s.cpu : which == 1 ? s.mem : which == 2 ? s.disk : s.net;
        if (v > scale) v = scale;
        int bh = static_cast<int>(v * static_cast<uint32_t>(h - 6) / scale);
        int bx = x + 2 + (HIST - dg.filled + i) * bw;
        if (bh > 0) gfx_fill_rect(bx, y + h - 3 - bh, bw > 1 ? bw - 1 : 1, bh, col);
    }
}

uint32_t peak(int which) {
    uint32_t m = 1;
    for (int i = 0; i < dg.filled; i++) {
        const Sample& s = dg.hist[i];
        uint32_t v = which == 2 ? s.disk : s.net;
        if (v > m) m = v;
    }
    return m;
}

void tile(int x, int y, int w, const char* label, const char* value, int which, uint32_t col, uint32_t scale) {
    const Theme& t = gfx_theme();
    gfx_round_rect(x, y, w, 120, 4, t.surface, t.border);
    gfx_draw_text(x + 10, y + 8, label, t.text_muted);
    gfx_draw_text_2x(x + 10, y + 28, value, t.text);
    spark(x + 10, y + 66, w - 20, 46, which, col, scale);
}

void draw_overview(int px, int py, int pw) {
    const Theme& t = gfx_theme();
    const Sample& s = last_sample();
    char v[24]; int p;
    int tw = (pw - 12) / 2;
    p = 0; ui_fmt_u(v, p, 24, s.cpu); ui_fmt_s(v, p, 24, "%");
    tile(px, py, tw, "CPU load (idle-tick ratio)", dg.filled ? v : "--", 0, t.accent, 100);
    p = 0; ui_fmt_u(v, p, 24, s.mem); ui_fmt_s(v, p, 24, "%");
    tile(px + tw + 12, py, tw, "Physical memory used", dg.filled ? v : "--", 1, t.success, 100);
    p = 0; ui_fmt_u(v, p, 24, s.disk); ui_fmt_s(v, p, 24, " ops");
    tile(px, py + 132, tw, "Disk sectors per interval", dg.filled ? v : "--", 2, t.warning, peak(2));
    p = 0; ui_fmt_u(v, p, 24, s.net); ui_fmt_s(v, p, 24, " pkts");
    tile(px + tw + 12, py + 132, tw, "Network packets per interval", dg.filled ? v : "--", 3, t.accent, peak(3));

    int y = py + 266;
    gfx_draw_text(px, y + 5, "Refresh:", t.text_muted);
    const char* lbl[3] = {"1 s", "2 s", "5 s"};
    for (int i = 0; i < 3; i++) ui_btn(px + 76 + i * 58, y, 52, 24, lbl[i], false, false, dg.interval_idx == i);
    char f[40]; p = 0;
    if (dg.mhz) { ui_fmt_s(f, p, 40, "TSC rate: "); ui_fmt_u(f, p, 40, dg.mhz); ui_fmt_s(f, p, 40, " MHz"); }
    else ui_fmt_s(f, p, 40, "TSC rate: measuring...");
    gfx_draw_text(px + 260, y + 5, f, t.text_muted);
}

void draw_processes(int px, int py, int pw, int ph) {
    const Theme& t = gfx_theme();
    const char* hdr = "ID  PPID NAME              STATE     PRI  CPU%  MEM   START";
    gfx_fill_rect(px, py, pw, 22, t.surface_alt);
    gfx_draw_text(px + 6, py + 3, hdr, t.text_muted, (pw - 12) / FONT_W);
    int y = py + 26;
    for (int i = 0; i < MAX_TASKS; i++) {
        const Task* tk = task_slot(i);
        if (!tk) continue;
        if (dg.selected == i) gfx_alpha_rect(px, y - 2, pw, 20, t.accent, 70);
        char row[96]; int p = 0;
        ui_fmt_u(row, p, 96, static_cast<uint32_t>(i)); while (p < 4) row[p++] = ' ';
        if (i == 0) ui_fmt_s(row, p, 96, "-"); else ui_fmt_u(row, p, 96, tk->parent);
        while (p < 9) row[p++] = ' ';
        ui_fmt_s(row, p, 96, tk->name); while (p < 27) row[p++] = ' ';
        ui_fmt_s(row, p, 96, state_name(tk->state)); while (p < 37) row[p++] = ' ';
        ui_fmt_u(row, p, 96, tk->priority ? tk->priority : 1); while (p < 42) row[p++] = ' ';
        ui_fmt_u(row, p, 96, dg.task_pct[i]); while (p < 48) row[p++] = ' ';
        ui_fmt_u(row, p, 96, task_mem_kb(*tk)); ui_fmt_s(row, p, 96, "K"); while (p < 54) row[p++] = ' ';
        ui_fmt_u(row, p, 96, tk->start_tick / 100); ui_fmt_s(row, p, 96, "s");
        row[p] = '\0';
        gfx_draw_text(px + 6, y, row, t.text, (pw - 12) / FONT_W);
        y += 20;
    }
    int by = py + ph - 30;
    ui_btn(px, by, 96, 26, "Priority -");
    ui_btn(px + 104, by, 96, 26, "Priority +");
    ui_btn(px + 208, by, 96, 26, "End Task", false, true);
    gfx_draw_text(px + 316, by + 5, dg.msg[0] ? dg.msg : "MEM = kernel + user stack pages", t.text_muted,
                  (pw - 320) / FONT_W);
}

void draw_kv(int x, int& y, const char* k, const char* v, uint32_t vcol) {
    const Theme& t = gfx_theme();
    gfx_draw_text(x, y, k, t.text_muted);
    gfx_draw_text(x + 170, y, v, vcol, 52);
    y += 20;
}

void draw_hardware(int px, int py, int pw) {
    const Theme& t = gfx_theme();
    int y = py;
    char b[64];
    cpu_brand(b, sizeof(b)); draw_kv(px, y, "CPU", b, t.text);
    cpu_features(b, sizeof(b)); draw_kv(px, y, "CPU features", b, t.text);
    draw_kv(px, y, "Cores", "1 (uniprocessor kernel, no SMP)", t.text);
    char f[32]; int p = 0;
    if (dg.mhz) { ui_fmt_u(f, p, 32, dg.mhz); ui_fmt_s(f, p, 32, " MHz (TSC vs PIT)"); }
    draw_kv(px, y, "Frequency", dg.mhz ? f : "measuring...", t.text);
    draw_kv(px, y, "Display", "Bochs VBE 1024x768x32, 1 output", t.text);
    draw_kv(px, y, "Input", "PS/2 keyboard IRQ1, PS/2 mouse IRQ12", t.text);
    p = 0; ui_fmt_s(b, p, 64, "ATA PIO primary, "); ui_fmt_u(b, p, 64, ata_sector_count() / 2048); ui_fmt_s(b, p, 64, " MB");
    draw_kv(px, y, "Storage", ata_ready() ? b : "No ATA disk", ata_ready() ? t.text : t.danger);
    draw_kv(px, y, "Timer / Clock", "8254 PIT 100 Hz, CMOS RTC", t.text);
    y += 6;
    gfx_draw_text(px, y, "PCI devices (bus:slot  vendor:device  class)", t.text_muted);
    y += 20;
    PciDevice devs[12];
    int n = pci_enumerate(devs, 12);
    const char* hex = "0123456789abcdef";
    for (int i = 0; i < n && y < py + 400; i++) {
        p = 0;
        ui_fmt_u(b, p, 64, devs[i].bus); ui_fmt_s(b, p, 64, ":"); ui_fmt_u(b, p, 64, devs[i].slot);
        ui_fmt_s(b, p, 64, "   ");
        for (int s = 12; s >= 0; s -= 4) b[p++] = hex[(devs[i].vendor_id >> s) & 0xF];
        b[p++] = ':';
        for (int s = 12; s >= 0; s -= 4) b[p++] = hex[(devs[i].device_id >> s) & 0xF];
        b[p] = '\0';
        ui_fmt_s(b, p, 64, "   ");
        ui_fmt_s(b, p, 64, pci_class(devs[i].class_code, devs[i].subclass));
        gfx_draw_text(px + 8, y, b, t.text, (pw - 16) / FONT_W);
        y += 18;
    }
    (void)pw;
}

void draw_storage(int px, int py, int pw) {
    const Theme& t = gfx_theme();
    int y = py;
    uint32_t used = fs_disk_used_sectors(), total = fs_disk_total_sectors();
    char b[64]; int p = 0;
    ui_fmt_u(b, p, 64, used / 2); ui_fmt_s(b, p, 64, " KB of "); ui_fmt_u(b, p, 64, total / 2); ui_fmt_s(b, p, 64, " KB");
    draw_kv(px, y, "TRFS v2 usage", b, t.text);
    ui_bar(px, y, pw - 8, 10, total ? static_cast<int>(used * 100 / total) : 0, t.accent);
    y += 22;
    int files = 0, dirs = 0;
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        const File* f = fs_slot(static_cast<int>(i));
        if (f) { if (f->is_dir) dirs++; else files++; }
    }
    p = 0; ui_fmt_u(b, p, 64, static_cast<uint32_t>(files)); ui_fmt_s(b, p, 64, " files, ");
    ui_fmt_u(b, p, 64, static_cast<uint32_t>(dirs)); ui_fmt_s(b, p, 64, " folders of ");
    ui_fmt_u(b, p, 64, FS_MAX_FILES); ui_fmt_s(b, p, 64, " slots");
    draw_kv(px, y, "Entries", b, t.text);
    draw_kv(px, y, "Mount", fs_persistent() ? "Persistent (LBA 1024+)" : "RAM only (no disk)", fs_persistent() ? t.success : t.warning);
    p = 0; ui_fmt_u(b, p, 64, kstats.ata_reads); draw_kv(px, y, "Sectors read", b, t.text);
    p = 0; ui_fmt_u(b, p, 64, kstats.ata_writes); draw_kv(px, y, "Sectors written", b, t.text);
    p = 0; ui_fmt_u(b, p, 64, kstats.ata_errors); draw_kv(px, y, "I/O errors", b, kstats.ata_errors ? t.danger : t.success);
    draw_kv(px, y, "SMART health", "N/A (ATA PIO driver has no SMART)", t.text_muted);
}

void draw_network(int px, int py) {
    const Theme& t = gfx_theme();
    NetStats ns = net_stats();
    int y = py;
    char b[48]; int p;
    draw_kv(px, y, "Adapter", ns.nic_ready ? "Intel 82540EM (e1000)" : "Not detected", ns.nic_ready ? t.text : t.danger);
    draw_kv(px, y, "Link", ns.link_up ? "Up" : "Down", ns.link_up ? t.success : t.danger);
    const char* hex = "0123456789ABCDEF";
    p = 0;
    for (int i = 0; i < 6; i++) { b[p++] = hex[ns.mac[i] >> 4]; b[p++] = hex[ns.mac[i] & 15]; if (i < 5) b[p++] = ':'; }
    b[p] = '\0';
    draw_kv(px, y, "MAC", b, t.text);
    net_format_ipv4(ns.ip, b, sizeof(b)); draw_kv(px, y, "IPv4 (DHCP)", ns.dhcp_ok ? b : "Not configured", t.text);
    net_format_ipv4(ns.gateway, b, sizeof(b)); draw_kv(px, y, "Gateway", b, t.text);
    net_format_ipv4(ns.dns, b, sizeof(b)); draw_kv(px, y, "DNS", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, ns.tx_packets); ui_fmt_s(b, p, 48, " pkts / "); ui_fmt_u(b, p, 48, ns.tx_bytes / 1024); ui_fmt_s(b, p, 48, " KB");
    draw_kv(px, y, "Transmitted", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, ns.rx_packets); ui_fmt_s(b, p, 48, " pkts / "); ui_fmt_u(b, p, 48, ns.rx_bytes / 1024); ui_fmt_s(b, p, 48, " KB");
    draw_kv(px, y, "Received", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.fw_blocked); draw_kv(px, y, "Firewall drops", b, t.text);
    draw_kv(px, y, "Connections", "1 outbound TCP client max, no listeners", t.text_muted);
    draw_kv(px, y, "NIC error counters", "N/A (e1000 stats regs not read)", t.text_muted);
}

void draw_kernel(int px, int py) {
    const Theme& t = gfx_theme();
    int y = py;
    char b[48]; int p;
    p = 0; ui_fmt_u(b, p, 48, timer_ticks() / 100); ui_fmt_s(b, p, 48, " s"); draw_kv(px, y, "Uptime", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.ctx_switches); draw_kv(px, y, "Context switches", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.syscalls); draw_kv(px, y, "INT 0x80 syscalls", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.user_faults); draw_kv(px, y, "Ring-3 faults contained", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.spurious); draw_kv(px, y, "Spurious IRQs", b, t.text);
    static const struct { int irq; const char* name; } IRQS[] = {
        {0, "IRQ 0  PIT timer"}, {1, "IRQ 1  keyboard"}, {11, "IRQ 11 PCI/e1000"}, {12, "IRQ 12 mouse"}, {14, "IRQ 14 ATA"}};
    for (const auto& q : IRQS) { p = 0; ui_fmt_u(b, p, 48, kstats.irq[q.irq]); draw_kv(px, y, q.name, b, t.text); }
    HeapStats hs = heap_stats();
    p = 0; ui_fmt_u(b, p, 48, hs.used / 1024); ui_fmt_s(b, p, 48, " KB used, "); ui_fmt_u(b, p, 48, hs.used_blocks); ui_fmt_s(b, p, 48, " blocks");
    draw_kv(px, y, "Kernel heap", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, hs.largest_free / 1024); ui_fmt_s(b, p, 48, " KB largest free");
    draw_kv(px, y, "Fragmentation", b, t.text);
    PmmStats pm = pmm_stats();
    p = 0; ui_fmt_u(b, p, 48, pm.used_frames); ui_fmt_s(b, p, 48, " / "); ui_fmt_u(b, p, 48, pm.total_frames); ui_fmt_s(b, p, 48, " 4K frames");
    draw_kv(px, y, "Physical frames", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, (reinterpret_cast<uint32_t>(__kernel_end) - 0x100000u) / 1024); ui_fmt_s(b, p, 48, " KB at 1 MB");
    draw_kv(px, y, "Kernel image", b, t.text);
}

void draw_security(int px, int py, int pw, int ph) {
    const Theme& t = gfx_theme();
    char b[48]; int p, y = py;
    p = 0; ui_fmt_u(b, p, 48, kstats.login_ok); ui_fmt_s(b, p, 48, " ok, "); ui_fmt_u(b, p, 48, kstats.login_fail); ui_fmt_s(b, p, 48, " failed");
    draw_kv(px, y, "Logins this boot", b, kstats.login_fail ? t.warning : t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.acl_denials); draw_kv(px, y, "ACL denials", b, t.text);
    p = 0; ui_fmt_u(b, p, 48, kstats.fim_violations); draw_kv(px, y, "Integrity violations", b, kstats.fim_violations ? t.danger : t.success);
    p = 0; ui_fmt_u(b, p, 48, kstats.alex_actions); draw_kv(px, y, "Alex actions", b, t.text);
    gfx_draw_text(px, y + 4, "Filter:", t.text_muted);
    ui_box(px + 64, y, 200, 24, dg.filter, true);
    ui_btn(px + pw - 60, y, 26, 24, "^");
    ui_btn(px + pw - 30, y, 26, 24, "v");
    y += 32;
    audit_timeline(px, y, pw, py + ph - y, dg.filter, dg.sec_scroll);
}

void draw_report(int px, int py, int pw, int ph) {
    const Theme& t = gfx_theme();
    static char rep[2048];
    build_report(rep, sizeof(rep));
    int y = py;
    for (const char* s = rep; *s && y < py + ph - 40; y += 16) {
        char ln[96]; int k = 0;
        while (*s && *s != '\n' && k < 95) ln[k++] = *s++;
        ln[k] = '\0';
        if (*s == '\n') s++;
        gfx_draw_text(px, y, ln, t.text, (pw - 4) / FONT_W);
    }
    ui_btn(px, py + ph - 30, 150, 26, "Export to disk", true);
    gfx_draw_text(px + 162, py + ph - 25, dg.msg, t.text_muted, (pw - 170) / FONT_W);
}
}  // namespace

// One-line live answers for Alex and the shell. Same sources as the Diagnostics tabs.
bool diag_query(const char* topic, char* out, int cap) {
    int p = 0;
    out[0] = '\0';
    const Sample& s = last_sample();
    if (strcmp(topic, "cpu") == 0) {
        line(out, p, cap, "CPU ", s.cpu, "% busy");
        if (dg.mhz) line(out, p, cap, " at ", dg.mhz, " MHz");
        int first = -1, second = -1;  // two highest task shares
        for (int i = 0; i < MAX_TASKS; i++) {
            if (!task_slot(i)) continue;
            if (first < 0 || dg.task_pct[i] > dg.task_pct[first]) { second = first; first = i; }
            else if (second < 0 || dg.task_pct[i] > dg.task_pct[second]) second = i;
        }
        if (first >= 0) ui_fmt_s(out, p, cap, "; busiest:");
        const int top2[2] = {first, second};
        for (int i : top2) {
            if (i < 0) continue;
            ui_fmt_s(out, p, cap, " "); ui_fmt_s(out, p, cap, task_slot(i)->name);
            line(out, p, cap, " ", dg.task_pct[i], "%");
        }
    } else if (strcmp(topic, "mem") == 0) {
        PmmStats pm = pmm_stats();
        line(out, p, cap, "RAM ", s.mem, "% used: ");
        line(out, p, cap, "", pm.used_frames * 4 / 1024, " MB of ");
        line(out, p, cap, "", pm.total_frames * 4 / 1024, " MB");
    } else if (strcmp(topic, "disk") == 0) {
        int files = 0;
        for (int i = 0; i < FS_MAX_FILES; i++) if (fs_slot(i)) files++;
        line(out, p, cap, "Disk ", fs_disk_used_sectors() / 2, " KB used of ");
        line(out, p, cap, "", fs_disk_total_sectors() / 2, " KB, ");
        line(out, p, cap, "", static_cast<uint32_t>(files), " files; ");
        line(out, p, cap, "", kstats.ata_reads, " reads, ");
        line(out, p, cap, "", kstats.ata_writes, " writes, ");
        line(out, p, cap, "", kstats.ata_errors, " errors");
    } else if (strcmp(topic, "net") == 0) {
        NetStats ns = net_stats();
        char ip[16]; net_format_ipv4(ns.ip, ip, sizeof(ip));
        ui_fmt_s(out, p, cap, ns.dhcp_ok ? "IP " : "No DHCP lease");
        if (ns.dhcp_ok) ui_fmt_s(out, p, cap, ip);
        ui_fmt_s(out, p, cap, ns.link_up ? ", link up, " : ", link down, ");
        line(out, p, cap, "", ns.rx_packets, " packets in, ");
        line(out, p, cap, "", ns.tx_packets, " out; firewall ");
        ui_fmt_s(out, p, cap, fw_enabled() ? "on, " : "off, ");
        line(out, p, cap, "", kstats.fw_blocked, " blocked");
    } else if (strcmp(topic, "tasks") == 0) {
        int n = 0;
        for (int i = 0; i < MAX_TASKS; i++) if (task_slot(i)) n++;
        line(out, p, cap, "", static_cast<uint32_t>(n), " tasks:");
        for (int i = 0; i < MAX_TASKS; i++) {
            const Task* tk = task_slot(i);
            if (!tk) continue;
            ui_fmt_s(out, p, cap, " "); ui_fmt_s(out, p, cap, tk->name);
            ui_fmt_s(out, p, cap, " ("); ui_fmt_s(out, p, cap, state_name(tk->state));
            line(out, p, cap, ", ", dg.task_pct[i], "% CPU)");
        }
    } else if (strcmp(topic, "uptime") == 0) {
        uint32_t sec = timer_ticks() / 100;
        line(out, p, cap, "Up ", sec / 3600, " h ");
        line(out, p, cap, "", sec / 60 % 60, " min ");
        line(out, p, cap, "", sec % 60, " s");
    } else if (strcmp(topic, "time") == 0) {
        DateTime d = rtc_now();
        line(out, p, cap, "", d.year, "-");
        if (d.month < 10) ui_fmt_s(out, p, cap, "0");
        line(out, p, cap, "", d.month, "-");
        if (d.day < 10) ui_fmt_s(out, p, cap, "0");
        line(out, p, cap, "", d.day, " ");
        if (d.hour < 10) ui_fmt_s(out, p, cap, "0");
        line(out, p, cap, "", d.hour, ":");
        if (d.minute < 10) ui_fmt_s(out, p, cap, "0");
        ui_fmt_u(out, p, cap, d.minute);
    } else if (strcmp(topic, "windows") == 0) {
        line(out, p, cap, "Desktop ", static_cast<uint32_t>(desktop_current_desk()), "; windows: ");
        char w[160];
        desktop_describe_windows(w, sizeof(w));
        ui_fmt_s(out, p, cap, w[0] ? w : "none");
    } else if (strcmp(topic, "security") == 0) {
        const IntegrityReport& ir = integrity_last();
        ui_fmt_s(out, p, cap, !ir.manifest ? "Integrity: no manifest; " : ir.boot_ok && ir.kernel_ok ? "Integrity OK; " : "Integrity ALERT; ");
        const FimReport& fr = fim_last();
        if (fr.has_baseline) line(out, p, cap, "file changes ", kstats.fim_violations, "; ");
        else ui_fmt_s(out, p, cap, "no file baseline; ");
        ui_fmt_s(out, p, cap, fw_enabled() ? "firewall on; " : "firewall off; ");
        line(out, p, cap, "", kstats.login_fail, " failed logins, ");
        line(out, p, cap, "", kstats.acl_denials, " access denials");
    } else {
        return false;
    }
    return true;
}

// Shell commands need one real CPU sample. In the CLI nothing samples, so take two a second apart,
// halting in between (HLT counts as idle). The desktop samples continuously, so it never waits.
void diag_prime() {
    if (dg.filled) return;
    diag_sample();
    uint32_t start = timer_ticks();
    while (timer_ticks() - start < INTERVALS[dg.interval_idx] + 2) kstat_idle_wait(cpu_wait);
    diag_sample();
}

void diag_load(int* cpu_pct, int* mem_pct) {
    *cpu_pct = last_sample().cpu;
    *mem_pct = last_sample().mem;
}

bool diag_set_tab(const char* tab) {
    int i = ui_tab_lookup(TABS, 8, tab);
    if (i < 0) return false;
    dg.tab = i;
    return true;
}

const char* diag_tab() { return TABS[dg.tab]; }

// Security event timeline from system/audit.log, newest first, case-insensitive filter.
// Shared by Diagnostics and Security Center; audit_read_all() enforces the admin-only rule.
void audit_timeline(int x, int y, int w, int h, const char* filter, int skip) {
    const Theme& t = gfx_theme();
    const char* log = audit_read_all();
    const char* lines[160]; int n = 0;
    for (const char* s = log; *s && n < 160; ) {
        lines[n++] = s;
        while (*s && *s != '\n') s++;
        if (*s) s++;
    }
    int rows = h / 18, shown = 0, skipped = 0;
    for (int i = n - 1; i >= 0 && shown < rows; i--) {
        char ln[100]; int k = 0;
        while (lines[i][k] && lines[i][k] != '\n' && k < 99) { ln[k] = lines[i][k]; k++; }
        ln[k] = '\0';
        if (!ln[0] || (filter && filter[0] && !ui_contains_ci(ln, filter))) continue;
        if (skipped++ < skip) continue;
        bool bad = ui_contains_ci(ln, "FAIL") || ui_contains_ci(ln, "DENIED") || ui_contains_ci(ln, "THROTTLED") ||
                   ui_contains_ci(ln, "VIOLATION") || ui_contains_ci(ln, "ALERT") || ui_contains_ci(ln, "EXPIRED");
        gfx_draw_text(x, y + shown * 18, ln, bad ? t.danger : t.text, (w - 4) / FONT_W);
        shown++;
    }
    if (shown == 0) gfx_draw_text(x, y, "No matching events", t.text_muted);
}

void diag_sample() {
    uint32_t now = timer_ticks();
    if (dg.last_tick && now - dg.last_tick < INTERVALS[dg.interval_idx]) return;
    uint64_t tsc = asm_rdtsc();
    if (dg.last_tick) {
        uint32_t dt = now - dg.last_tick;
        Sample s = {};
        uint32_t idle = kstats.idle_ticks - dg.last_idle;
        s.cpu = static_cast<uint8_t>(idle >= dt ? 0 : 100 - idle * 100 / dt);
        PmmStats pm = pmm_stats();
        s.mem = static_cast<uint8_t>(pm.total_frames ? pm.used_frames * 100 / pm.total_frames : 0);
        uint32_t ata = kstats.ata_reads + kstats.ata_writes;
        NetStats ns = net_stats();
        uint32_t pk = ns.rx_packets + ns.tx_packets;
        s.disk = static_cast<uint16_t>(ata - dg.last_ata);
        s.net = static_cast<uint16_t>(pk - dg.last_pkts);
        dg.hist[dg.head] = s;
        dg.head = (dg.head + 1) % HIST;
        if (dg.filled < HIST) dg.filled++;
        // TSC cycles per second, kept in 32 bits: shift first, no 64-bit division (no libgcc).
        uint32_t d = static_cast<uint32_t>((tsc - dg.last_tsc) >> 10);
        dg.mhz = d / dt * 100 / 1000 * 1024 / 1000;
        for (int i = 0; i < MAX_TASKS; i++) {
            const Task* tk = task_slot(i);
            uint32_t used = tk ? tk->ticks_used : 0;
            dg.task_pct[i] = used >= dg.task_prev[i] ? (used - dg.task_prev[i]) * 100 / dt : 0;
            if (dg.task_pct[i] > 100) dg.task_pct[i] = 100;
            dg.task_prev[i] = used;
        }
    }
    dg.last_tick = now;
    dg.last_tsc = tsc;
    dg.last_idle = kstats.idle_ticks;
    dg.last_ata = kstats.ata_reads + kstats.ata_writes;
    NetStats ns = net_stats();
    dg.last_pkts = ns.rx_packets + ns.tx_packets;
}

int diag_report(char* out, int cap) { return build_report(out, cap); }

void diag_draw(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    gfx_fill_rect(cx + 4, cy + 4, 124, ch - 8, t.surface_alt);
    for (int i = 0; i < 8; i++) ui_btn(cx + 8, cy + 8 + i * 28, 116, 24, TABS[i], i == dg.tab);
    int px = cx + 140, py = cy + 12, pw = cw - 150, ph = ch - 24;
    gfx_draw_text_2x(px, py, TABS[dg.tab], t.text);
    py += 42; ph -= 42;
    switch (dg.tab) {
        case 0: draw_overview(px, py, pw); break;
        case 1: draw_processes(px, py, pw, ph); break;
        case 2: draw_hardware(px, py, pw); break;
        case 3: draw_storage(px, py, pw); break;
        case 4: draw_network(px, py); break;
        case 5: draw_kernel(px, py); break;
        case 6: draw_security(px, py, pw, ph); break;
        default: draw_report(px, py, pw, ph); break;
    }
}

void diag_click(int rx, int ry, int cw, int ch) {
    for (int i = 0; i < 8; i++) {
        if (ui_in(rx, ry, 8, 8 + i * 28, 116, 24)) { dg.tab = i; dg.msg[0] = '\0'; return; }
    }
    int px = 140, py = 54, pw = cw - 150, ph = ch - 66;
    if (dg.tab == 0) {
        for (int i = 0; i < 3; i++) {
            if (ui_in(rx, ry, px + 76 + i * 58, py + 266, 52, 24)) { dg.interval_idx = i; dg.filled = 0; dg.last_tick = 0; }
        }
    } else if (dg.tab == 1) {
        int y = py + 26;
        for (int i = 0; i < MAX_TASKS; i++) {
            if (!task_slot(i)) continue;
            if (ui_in(rx, ry, px, y - 2, pw, 20)) { dg.selected = i; return; }
            y += 20;
        }
        int by = py + ph - 30;
        const Task* tk = task_slot(dg.selected);
        if (!tk) return;
        int pri = tk->priority ? tk->priority : 1;
        if (ui_in(rx, ry, px, by, 96, 26) || ui_in(rx, ry, px + 104, by, 96, 26)) {
            pri += ui_in(rx, ry, px, by, 96, 26) ? -1 : 1;
            shell_copy(dg.msg, sizeof(dg.msg), task_set_priority(dg.selected, static_cast<uint8_t>(pri))
                                                   ? "Priority updated" : "Priority must stay in 1..4");
        } else if (ui_in(rx, ry, px + 208, by, 96, 26)) {
            KillStatus ks = task_kill(dg.selected);
            shell_copy(dg.msg, sizeof(dg.msg), ks == KillStatus::Ok ? "Task ended" :
                                               ks == KillStatus::IsShell ? "Task 0 runs the desktop" : "No such task");
            if (ks == KillStatus::Ok) audit_log("TASK_KILLED", tk->name);
        }
    } else if (dg.tab == 6) {
        if (ui_in(rx, ry, px + pw - 60, py + 80, 26, 24)) dg.sec_scroll += 5;
        if (ui_in(rx, ry, px + pw - 30, py + 80, 26, 24)) dg.sec_scroll = dg.sec_scroll > 5 ? dg.sec_scroll - 5 : 0;
    } else if (dg.tab == 7 && ui_in(rx, ry, px, py + ph - 30, 150, 26)) {
        static char rep[2048];
        int len = build_report(rep, sizeof(rep));
        fs_mkdir("reports");
        FsStatus st = fs_write("reports/diagnostics.txt", rep, static_cast<uint32_t>(len));
        shell_copy(dg.msg, sizeof(dg.msg), st == FsStatus::Ok ? "Saved /reports/diagnostics.txt" : "Export failed: disk full or denied");
    }
}

void diag_key(int key) {
    if (dg.tab == 6) {
        ui_type_char(dg.filter, sizeof(dg.filter), key);
        dg.sec_scroll = 0;
    } else if (dg.tab == 1 && (key == KEY_UP || key == KEY_DOWN)) {
        for (int step = 0; step < MAX_TASKS; step++) {
            dg.selected = (dg.selected + (key == KEY_UP ? MAX_TASKS - 1 : 1)) % MAX_TASKS;
            if (task_slot(dg.selected)) break;
        }
    }
}
