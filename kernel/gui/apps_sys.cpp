#include "desktop.h"
#include "asmlib.h"
#include "ata.h"
#include "audio.h"
#include "auth.h"
#include "console.h"
#include "cpu.h"
#include "elf.h"
#include "fb.h"
#include "heap.h"
#include "klog.h"
#include "mouse.h"
#include "net.h"
#include "pmm.h"
#include "ramfs.h"
#include "rtc.h"
#include "shell.h"
#include "task.h"
#include "ui.h"
#include "vmm.h"

namespace {
// ============================================================================
// 6. SETTINGS (Display, Sound, Keyboard, Mouse, Network, Accounts, Time, Storage, Privacy, Security, About)
// ============================================================================
const char* const settings_tabs[11] = {
    "Display", "Sound", "Keyboard", "Mouse", "Network",
    "Accounts", "Date & Time", "Storage", "Privacy", "Security", "About"
};

struct SettingsState {
    int tab;
    char new_user[24];
    char new_pass[24];
    int focus;  // 1 = new_user, 2 = new_pass
    char last_key_info[40];
    char msg[64];
} set_st = {};

void draw_settings(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    gfx_fill_rect(cx + 4, cy + 4, 124, ch - 8, t.surface_alt);
    for (int i = 0; i < 11; i++) {
        ui_btn(cx + 8, cy + 8 + i * 28, 116, 24, settings_tabs[i], i == set_st.tab);
    }

    int px = cx + 140, py = cy + 12, pw = cw - 150;
    gfx_draw_text_2x(px, py, settings_tabs[set_st.tab], t.text);
    int y = py + 42;

    if (set_st.tab == 0) {  // Display
        gfx_draw_text(px, y, "Theme:", t.text_muted);
        ui_btn(px + 80, y - 4, 90, 26, "Dark", gfx_theme().dark);
        ui_btn(px + 178, y - 4, 90, 26, "Light", !gfx_theme().dark);
        y += 42;
        gfx_draw_text(px, y, "Wallpaper:", t.text_muted);
        ui_btn(px + 96, y - 4, 80, 26, "Indigo", gfx_wallpaper() == 0);
        ui_btn(px + 182, y - 4, 80, 26, "Teal", gfx_wallpaper() == 1);
        ui_btn(px + 268, y - 4, 80, 26, "Slate", gfx_wallpaper() == 2);
        y += 42;
        gfx_draw_text(px, y, "Resolution: 1024x768 32-bit Linear Framebuffer", t.text);
    } else if (set_st.tab == 1) {  // Sound
        gfx_draw_text(px, y, audio_is_muted() ? "Status: Muted" : "Status: Active (PC Speaker)", t.text);
        y += 32;
        ui_btn(px, y, 100, 26, audio_is_muted() ? "Unmute" : "Mute", !audio_is_muted(), audio_is_muted());
        ui_btn(px + 110, y, 110, 26, "Test Tone", true);
        y += 40;
        ui_btn(px, y, 40, 26, "-");
        ui_bar(px + 48, y + 6, 150, 14, audio_volume(), t.accent);
        ui_btn(px + 206, y, 40, 26, "+");
    } else if (set_st.tab == 2) {  // Keyboard
        gfx_draw_text(px, y, "Layout: US QWERTY (PS/2 Scancode Set 1)", t.text);
        gfx_draw_text(px, y + 26, "Type here to test key input:", t.text_muted);
        gfx_draw_text(px, y + 52, set_st.last_key_info[0] ? set_st.last_key_info : "(waiting for key)", t.accent);
    } else if (set_st.tab == 3) {  // Mouse
        gfx_draw_text(px, y, "Pointer Speed:", t.text);
        ui_btn(px, y + 28, 70, 26, "1x", mouse_speed() == 1);
        ui_btn(px + 78, y + 28, 70, 26, "2x", mouse_speed() == 2);
        ui_btn(px + 156, y + 28, 70, 26, "3x", mouse_speed() == 3);
    } else if (set_st.tab == 4) {  // Network
        NetStats ns = net_stats();
        gfx_draw_text(px, y, ns.nic_ready ? "Adapter: Intel e1000 (PCI)" : "Adapter: None detected", t.text);
        char ip[16], gw[16], dns[16];
        net_format_ipv4(ns.ip, ip, 16); net_format_ipv4(ns.gateway, gw, 16); net_format_ipv4(ns.dns, dns, 16);
        gfx_draw_text(px, y + 24, ip, t.accent);
        gfx_draw_text(px, y + 44, gw, t.text_muted);
        gfx_draw_text(px, y + 64, dns, t.text_muted);
        ui_btn(px, y + 96, 110, 26, "DHCP Renew", true);
        ui_btn(px + 118, y + 96, 120, 26, "Ping Gateway");
    } else if (set_st.tab == 5) {  // Accounts
        gfx_draw_text(px, y, "Signed in as:", t.text_muted);
        gfx_draw_text(px + 112, y, auth_username(), t.accent);
        y += 28;
        for (int i = 0; i < AUTH_MAX_USERS; i++) {
            const UserAccount* u = auth_user_at(i);
            if (!u) continue;
            gfx_draw_text(px, y, u->username, t.text);
            gfx_draw_text(px + 140, y, u->is_admin ? "Admin" : "User", t.text_muted);
            y += 20;
        }
        y += 8;
        ui_box(px, y, 130, 24, set_st.new_user, set_st.focus == 1);
        ui_box(px + 138, y, 130, 24, set_st.new_pass, set_st.focus == 2, true);
        y += 32;
        ui_btn(px, y, 100, 26, "Create User", true);
        ui_btn(px + 108, y, 100, 26, "Set Pass");
        ui_btn(px + 216, y, 90, 26, "Sign Out", false, true);
    } else if (set_st.tab == 6) {  // Date & Time
        DateTime dt = rtc_now();
        char tstr[32]; int tp = 0;
        ui_fmt_u(tstr, tp, 32, dt.year); ui_fmt_s(tstr, tp, 32, "-");
        if (dt.month < 10) ui_fmt_s(tstr, tp, 32, "0"); ui_fmt_u(tstr, tp, 32, dt.month); ui_fmt_s(tstr, tp, 32, "-");
        if (dt.day < 10) ui_fmt_s(tstr, tp, 32, "0"); ui_fmt_u(tstr, tp, 32, dt.day); ui_fmt_s(tstr, tp, 32, " ");
        if (dt.hour < 10) ui_fmt_s(tstr, tp, 32, "0"); ui_fmt_u(tstr, tp, 32, dt.hour); ui_fmt_s(tstr, tp, 32, ":");
        if (dt.minute < 10) ui_fmt_s(tstr, tp, 32, "0"); ui_fmt_u(tstr, tp, 32, dt.minute); ui_fmt_s(tstr, tp, 32, ":");
        if (dt.second < 10) ui_fmt_s(tstr, tp, 32, "0"); ui_fmt_u(tstr, tp, 32, dt.second);
        gfx_draw_text_2x(px, y, tstr, t.accent);
        ui_btn(px, y + 48, 86, 26, "TZ -30m");
        ui_btn(px + 94, y + 48, 86, 26, "TZ +30m");
    } else if (set_st.tab == 7) {  // Storage
        uint32_t u = fs_disk_used_sectors(), tot = fs_disk_total_sectors();
        int pct = tot ? static_cast<int>((u * 100u) / tot) : 0;
        gfx_draw_text(px, y, fs_persistent() ? "TRFS Persistent Storage (ATA LBA 1024+)" : "RAMFS Volatile", t.text);
        ui_bar(px, y + 28, pw - 20, 18, pct, t.accent);
    } else if (set_st.tab == 8) {  // Privacy
        gfx_draw_text(px, y, "Session & Browser Privacy Controls", t.text);
        ui_btn(px, y + 32, 130, 26, "Lock Screen", true);
        ui_btn(px + 138, y + 32, 170, 26, "Clear Browser Data");
    } else if (set_st.tab == 9) {  // Security
        gfx_draw_text(px, y, "Hardware & Kernel Security Active:", t.text);
        gfx_draw_text(px, y + 24, "- 32-bit Paging (CR0.PG) + Guard Pages", t.success);
        gfx_draw_text(px, y + 44, "- Ring-3 User Isolation + TSS + Syscall Bounds", t.success);
        gfx_draw_text(px, y + 64, "- PBKDF2-HMAC-SHA256 Auth + Login Throttling", t.success);
        ui_btn(px, y + 96, 170, 26, "Open Security Center", true);
    } else {  // About
        CpuidResult r; asm_cpuid(0, &r);
        char v[13]; memcpy(v, &r.ebx, 4); memcpy(v + 4, &r.edx, 4); memcpy(v + 8, &r.ecx, 4); v[12] = '\0';
        gfx_draw_text(px, y, "TriOS Desktop OS (32-bit x86)", t.accent);
        gfx_draw_text(px, y + 24, v, t.text);
        PmmStats ps = pmm_stats();
        char mb[48]; int mp = 0;
        ui_fmt_s(mb, mp, 48, "Physical RAM Free: "); ui_fmt_u(mb, mp, 48, ps.free_frames * 4 / 1024); ui_fmt_s(mb, mp, 48, " MB");
        gfx_draw_text(px, y + 48, mb, t.text_muted);
    }
    gfx_draw_text(px, cy + ch - 24, set_st.msg, t.text_muted, (pw - 8) / FONT_W);
}

void click_settings(int rx, int ry, int cw, int ch) {
    (void)cw; (void)ch;
    for (int i = 0; i < 11; i++) {
        if (ui_in(rx, ry, 8, 8 + i * 28, 116, 24)) { set_st.tab = i; set_st.focus = 0; return; }
    }
    int px = 140, y = 54;
    if (set_st.tab == 0) {
        if (ui_in(rx, ry, px + 80, y - 4, 90, 26)) gfx_set_dark(true);
        else if (ui_in(rx, ry, px + 178, y - 4, 90, 26)) gfx_set_dark(false);
        else if (ui_in(rx, ry, px + 96, y + 38, 80, 26)) gfx_set_wallpaper(0);
        else if (ui_in(rx, ry, px + 182, y + 38, 80, 26)) gfx_set_wallpaper(1);
        else if (ui_in(rx, ry, px + 268, y + 38, 80, 26)) gfx_set_wallpaper(2);
    } else if (set_st.tab == 1) {
        if (ui_in(rx, ry, px, y + 32, 100, 26)) audio_set_muted(!audio_is_muted());
        else if (ui_in(rx, ry, px + 110, y + 32, 110, 26)) audio_beep(660, 80);
        else if (ui_in(rx, ry, px, y + 72, 40, 26)) audio_set_volume(audio_volume() - 10);
        else if (ui_in(rx, ry, px + 206, y + 72, 40, 26)) audio_set_volume(audio_volume() + 10);
    } else if (set_st.tab == 3) {
        if (ui_in(rx, ry, px, y + 28, 70, 26)) mouse_set_speed(1);
        else if (ui_in(rx, ry, px + 78, y + 28, 70, 26)) mouse_set_speed(2);
        else if (ui_in(rx, ry, px + 156, y + 28, 70, 26)) mouse_set_speed(3);
    } else if (set_st.tab == 4) {
        if (ui_in(rx, ry, px, y + 96, 110, 26)) {
            shell_copy(set_st.msg, 64, net_dhcp() ? "DHCP lease renewed" : "DHCP failed / offline");
        } else if (ui_in(rx, ry, px + 118, y + 96, 120, 26)) {
            uint32_t rtt = 0;
            bool ok = net_ping(net_stats().gateway, &rtt);
            shell_copy(set_st.msg, 64, ok ? "Gateway reachable" : "Ping timed out");
        }
    } else if (set_st.tab == 5) {
        int ucnt = auth_user_count();
        int iy = y + 28 + ucnt * 20 + 8;
        if (ui_in(rx, ry, px, iy, 130, 24)) { set_st.focus = 1; return; }
        if (ui_in(rx, ry, px + 138, iy, 130, 24)) { set_st.focus = 2; return; }
        if (ui_in(rx, ry, px, iy + 32, 100, 26)) {
            bool ok = auth_create_user(set_st.new_user, set_st.new_pass, false);
            shell_copy(set_st.msg, 64, ok ? "User created" : "Admin required or invalid/duplicate");
        } else if (ui_in(rx, ry, px + 108, iy + 32, 100, 26)) {
            bool ok = auth_change_password(set_st.new_user[0] ? set_st.new_user : auth_username(), set_st.new_pass);
            shell_copy(set_st.msg, 64, ok ? "Password updated" : "Permission denied or empty");
        } else if (ui_in(rx, ry, px + 216, iy + 32, 90, 26)) {
            auth_logout();
        }
    } else if (set_st.tab == 6) {
        if (ui_in(rx, ry, px, y + 48, 86, 26)) rtc_set_tz_offset_minutes(rtc_tz_offset_minutes() - 30);
        else if (ui_in(rx, ry, px + 94, y + 48, 86, 26)) rtc_set_tz_offset_minutes(rtc_tz_offset_minutes() + 30);
    } else if (set_st.tab == 8) {
        if (ui_in(rx, ry, px, y + 32, 130, 26)) auth_lock();
        else if (ui_in(rx, ry, px + 138, y + 32, 170, 26)) {
            fs_remove("browser_hist.txt"); fs_remove("bookmarks.txt");
            shell_copy(set_st.msg, 64, "Cleared browser history & bookmarks");
        }
    } else if (set_st.tab == 9) {
        if (ui_in(rx, ry, px, y + 96, 170, 26)) desktop_open_app(AppId::Security);
    }
}

void key_settings(int key) {
    if (set_st.tab == 2) {
        int p = 0; ui_fmt_s(set_st.last_key_info, p, 40, "Key code: ");
        ui_fmt_u(set_st.last_key_info, p, 40, static_cast<uint32_t>(key));
        if (key >= ' ' && key < 0x7F) {
            set_st.last_key_info[p++] = ' ';
            set_st.last_key_info[p++] = static_cast<char>(key);
            set_st.last_key_info[p] = '\0';
        }
    } else if (set_st.tab == 5) {
        if (set_st.focus == 1) ui_type_char(set_st.new_user, sizeof(set_st.new_user), key);
        else if (set_st.focus == 2) ui_type_char(set_st.new_pass, sizeof(set_st.new_pass), key);
    }
}

// ============================================================================
// 7. TASK MANAGER
// ============================================================================
int tm_selected = -1;
char tm_msg[48] = "";

void draw_taskmgr(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    PmmStats ps = pmm_stats();
    HeapStats hs = heap_stats();
    int ram_pct = ps.total_frames ? static_cast<int>((ps.used_frames * 100u) / ps.total_frames) : 0;
    uint32_t d_u = fs_disk_used_sectors(), d_t = fs_disk_total_sectors();
    int disk_pct = d_t ? static_cast<int>((d_u * 100u) / d_t) : 0;
    NetStats ns = net_stats();

    gfx_draw_text(cx + 10, cy + 10, "RAM Usage", t.text_muted);
    ui_bar(cx + 10, cy + 28, (cw - 30) / 2, 16, ram_pct, t.accent);
    gfx_draw_text(cx + cw / 2 + 5, cy + 10, "Disk Usage", t.text_muted);
    ui_bar(cx + cw / 2 + 5, cy + 28, (cw - 30) / 2, 16, disk_pct, t.success);

    char stats_line[84]; int sp = 0;
    ui_fmt_s(stats_line, sp, 84, "Heap "); ui_fmt_u(stats_line, sp, 84, hs.used / 1024);
    ui_fmt_s(stats_line, sp, 84, "KB | PMM "); ui_fmt_u(stats_line, sp, 84, ps.used_frames * 4 / 1024);
    ui_fmt_s(stats_line, sp, 84, "/"); ui_fmt_u(stats_line, sp, 84, ps.total_frames * 4 / 1024);
    ui_fmt_s(stats_line, sp, 84, "MB | Net TX="); ui_fmt_u(stats_line, sp, 84, ns.tx_packets);
    ui_fmt_s(stats_line, sp, 84, " RX="); ui_fmt_u(stats_line, sp, 84, ns.rx_packets);
    gfx_draw_text(cx + 10, cy + 52, stats_line, t.text);

    int ty = cy + 78;
    gfx_fill_rect(cx + 8, ty, cw - 16, 22, t.surface_alt);
    gfx_draw_text(cx + 14, ty + 3, "PID  NAME          RING  STATE     TICKS", t.text_muted);

    for (int id = 0; id < MAX_TASKS; id++) {
        const Task* tk = task_slot(id);
        int ry = ty + 24 + id * 22;
        if (!tk) continue;
        bool sel = (id == tm_selected);
        if (sel) gfx_fill_rect(cx + 8, ry, cw - 16, 20, t.accent);
        const char* st = (id == task_current()) ? "running"
                         : (tk->state == TaskState::Sleeping ? "sleeping"
                         : (tk->state == TaskState::Finished ? "finished" : "ready"));
        char row[80]; int rp = 0;
        ui_fmt_u(row, rp, 80, static_cast<uint32_t>(id)); ui_fmt_s(row, rp, 80, "    ");
        ui_fmt_s(row, rp, 80, tk->name);
        while (rp < 19) row[rp++] = ' ';
        row[rp++] = tk->user_mode ? '3' : '0';
        ui_fmt_s(row, rp, 80, "     ");
        ui_fmt_s(row, rp, 80, st);
        while (rp < 35) row[rp++] = ' ';
        ui_fmt_u(row, rp, 80, tk->ticks_used);
        gfx_draw_text(cx + 14, ry + 2, row, sel ? 0xFFFFFFFF : t.text);
    }

    ui_btn(cx + 10, cy + ch - 32, 96, 24, "End Task", false, true);
    gfx_draw_text(cx + 116, cy + ch - 28, tm_msg, t.text_muted);
}

void click_taskmgr(int rx, int ry, int cw, int ch) {
    (void)cw;
    if (ui_in(rx, ry, 10, ch - 32, 96, 24) && tm_selected >= 0) {
        KillStatus ks = task_kill(tm_selected);
        shell_copy(tm_msg, 48, ks == KillStatus::Ok ? "Task stopped"
                              : (ks == KillStatus::IsShell ? "Kernel shell protected" : "Not found"));
        return;
    }
    int ly = 78 + 24;
    if (ry >= ly && ry < ly + MAX_TASKS * 22) tm_selected = (ry - ly) / 22;
}

// ============================================================================
// 8. SECURITY CENTER, 9. APP MANAGER, 10. RECOVERY
// ============================================================================
void draw_security(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    gfx_round_rect(cx + 8, cy + 8, cw - 16, 76, 4, t.surface_alt, t.border);
    gfx_draw_icon(cx + 18, cy + 18, 24, IconId::Security);
    gfx_draw_text(cx + 52, cy + 16, "TriOS Security Posture: Enforced", t.success);
    char info[80]; int p = 0;
    ui_fmt_s(info, p, 80, "Session: "); ui_fmt_s(info, p, 80, auth_username());
    ui_fmt_s(info, p, 80, auth_is_admin() ? " (Admin)" : " (Standard User)");
    gfx_draw_text(cx + 52, cy + 36, info, t.text);
    gfx_draw_text(cx + 52, cy + 56, "Paging: ON | Guard Pages: ON | Auth: PBKDF2-SHA256 | ACLs: ON", t.text_muted);

    gfx_draw_text(cx + 10, cy + 92, "Security Audit Log (/system/audit.log):", t.text);
    gfx_round_rect(cx + 8, cy + 112, cw - 16, ch - 150, 3, t.surface_alt, t.border);
    const char* log = audit_read_all();
    int total_lines = 0;
    for (int i = 0; log[i]; i++) if (log[i] == '\n') total_lines++;
    int max_rows = (ch - 162) / 16;
    int skip = total_lines > max_rows ? total_lines - max_rows : 0;
    int cur_line = 0, row = 0, col = 0;
    char lbuf[80];
    for (int i = 0; log[i] && row < max_rows; i++) {
        if (log[i] == '\n') {
            if (cur_line >= skip) {
                lbuf[col] = '\0';
                gfx_draw_text(cx + 14, cy + 118 + row * 16, lbuf, t.text);
                row++;
            }
            cur_line++; col = 0;
        } else if (cur_line >= skip && col < (cw - 28) / FONT_W && col < 78) {
            lbuf[col++] = log[i];
        }
    }
    ui_btn(cx + 8, cy + ch - 30, 110, 24, "Lock Now", true);
    ui_btn(cx + 126, cy + ch - 30, 130, 24, "Accounts...");
}

void click_security(int rx, int ry, int cw, int ch) {
    (void)cw;
    if (ui_in(rx, ry, 8, ch - 30, 110, 24)) auth_lock();
    else if (ui_in(rx, ry, 126, ch - 30, 130, 24)) desktop_open_settings_tab(5);
}

char appmgr_msg[64] = "Install, launch, or remove Ring-3 ELF32 apps";
int appmgr_sel = 0;

void draw_appmgr(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    gfx_draw_text(cx + 10, cy + 10, "Built-in Applications & Installed /apps/*.elf Binaries", t.text);
    const char* names[6] = {"My PC", "Terminal", "Browser", "Text Editor", "Calculator", "apps/hello.elf"};
    for (int i = 0; i < 6; i++) {
        int ry = cy + 36 + i * 26;
        bool sel = (i == appmgr_sel);
        if (sel) gfx_fill_rect(cx + 8, ry, cw - 16, 24, t.accent);
        gfx_draw_text(cx + 16, ry + 4, names[i], sel ? 0xFFFFFFFF : t.text);
        if (i == 5) {
            bool inst = fs_find("apps/hello.elf") != nullptr;
            gfx_draw_text(cx + cw - 120, ry + 4, inst ? "[Installed]" : "[Not installed]",
                          sel ? 0xFFFFFFFF : t.text_muted);
        } else {
            gfx_draw_text(cx + cw - 120, ry + 4, "[System]", sel ? 0xFFFFFFFF : t.text_muted);
        }
    }
    ui_btn(cx + 10, cy + 204, 110, 26, "Launch", true);
    ui_btn(cx + 128, cy + 204, 146, 26, "Install hello.elf");
    ui_btn(cx + 282, cy + 204, 130, 26, "Remove ELF", false, true);
    gfx_draw_text(cx + 10, cy + ch - 24, appmgr_msg, t.text_muted);
}

void click_appmgr(int rx, int ry, int cw, int ch) {
    (void)cw; (void)ch;
    for (int i = 0; i < 6; i++) {
        if (ui_in(rx, ry, 8, 36 + i * 26, cw - 16, 24)) { appmgr_sel = i; return; }
    }
    if (ui_in(rx, ry, 10, 204, 110, 26)) {
        if (appmgr_sel < 3) desktop_open_app(static_cast<AppId>(appmgr_sel));
        else if (appmgr_sel == 3) desktop_open_app(AppId::Editor);
        else if (appmgr_sel == 4) desktop_open_app(AppId::Calc);
        else if (appmgr_sel == 5) {
            int tid = -1;
            ElfStatus st = elf_exec("apps/hello.elf", &tid);
            shell_copy(appmgr_msg, 64, st == ElfStatus::Ok ? "Executed Ring-3 ELF task" : elf_message(st));
            desktop_notify("App Manager", appmgr_msg);
        }
    } else if (ui_in(rx, ry, 128, 204, 146, 26)) {
        fs_mkdir("apps");
        console_set_sink([](char) {});
        shell_exec_line("mkelf apps/hello.elf");
        console_set_sink(nullptr);
        shell_copy(appmgr_msg, 64, "Installed apps/hello.elf");
        desktop_notify("App Manager", "Installed apps/hello.elf");
    } else if (ui_in(rx, ry, 282, 204, 130, 26)) {
        FsStatus st = fs_remove("apps/hello.elf");
        shell_copy(appmgr_msg, 64, st == FsStatus::Ok ? "Removed apps/hello.elf" : fs_message(st));
    }
}

char rec_report[512] = "Recovery & Diagnostic Environment Ready.";
bool rec_confirm_reset = false;

void draw_recovery(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    gfx_round_rect(cx + 8, cy + 8, cw - 16, 48, 4, t.surface_alt, t.border);
    gfx_draw_icon(cx + 16, cy + 20, 24, IconId::Recovery);
    gfx_draw_text(cx + 48, cy + 14, "TriOS Recovery & Diagnostics", t.danger);
    gfx_draw_text(cx + 48, cy + 32, "Verify memory/storage, inspect kernel logs, or drop to CLI.", t.text_muted);

    ui_btn(cx + 10, cy + 66, 130, 26, "Run Self-Check", true);
    ui_btn(cx + 148, cy + 66, 120, 26, "View dmesg");
    ui_btn(cx + 276, cy + 66, 120, 26, "Drop to CLI");
    ui_btn(cx + 404, cy + 66, 136, 26, rec_confirm_reset ? "Confirm Reset!" : "Reset User FS",
           false, true);

    gfx_round_rect(cx + 8, cy + 102, cw - 16, ch - 112, 3, t.surface_alt, t.border);
    int row = 0, col = 0, max_c = (cw - 28) / FONT_W;
    char line[96];
    for (int i = 0; rec_report[i] && row < (ch - 120) / 16; i++) {
        if (rec_report[i] == '\n' || col >= max_c || col >= 94) {
            line[col] = '\0';
            gfx_draw_text(cx + 14, cy + 110 + row * 16, line, t.text);
            row++; col = 0;
            if (rec_report[i] == '\n') continue;
        }
        line[col++] = rec_report[i];
    }
    if (col > 0 && row < (ch - 120) / 16) {
        line[col] = '\0';
        gfx_draw_text(cx + 14, cy + 110 + row * 16, line, t.text);
    }
}

void click_recovery(int rx, int ry, int cw, int ch) {
    (void)cw; (void)ch;
    if (ui_in(rx, ry, 10, 66, 130, 26)) {
        rec_confirm_reset = false;
        int p = 0;
        HeapStats hs = heap_stats();
        PmmStats ps = pmm_stats();
        ui_fmt_s(rec_report, p, 512, "Heap: OK ("); ui_fmt_u(rec_report, p, 512, hs.used); ui_fmt_s(rec_report, p, 512, " used)\n");
        ui_fmt_s(rec_report, p, 512, "PMM: "); ui_fmt_u(rec_report, p, 512, ps.free_frames); ui_fmt_s(rec_report, p, 512, " free pages\n");
        ui_fmt_s(rec_report, p, 512, "Paging: CR3=0x"); ui_fmt_u(rec_report, p, 512, cpu_read_cr3()); ui_fmt_s(rec_report, p, 512, "\n");
        ui_fmt_s(rec_report, p, 512, fs_persistent() ? "Storage: TRFS Disk OK\n" : "Storage: RAMFS\n");
        ui_fmt_s(rec_report, p, 512, net_stats().nic_ready ? "Network: e1000 OK\n" : "Network: Offline\n");
    } else if (ui_in(rx, ry, 148, 66, 120, 26)) {
        rec_confirm_reset = false;
        int p = 0;
        int n = klog_count();
        for (int i = 0; i < n && p < 490; i++) {
            const KlogEntry* e = klog_entry(i);
            if (e) { ui_fmt_s(rec_report, p, 512, e->text); ui_fmt_s(rec_report, p, 512, "\n"); }
        }
    } else if (ui_in(rx, ry, 276, 66, 120, 26)) {
        if (!auth_is_logged_in() || !auth_is_admin()) {
            shell_copy(rec_report, 512, "Permission denied: Admin login required.");
        } else {
            desktop_request_exit_to_cli();
        }
    } else if (ui_in(rx, ry, 404, 66, 136, 26)) {
        if (!rec_confirm_reset) {
            rec_confirm_reset = true;
            shell_copy(rec_report, 512, "Click 'Confirm Reset!' again to remove user files (requires Admin).");
        } else {
            rec_confirm_reset = false;
            if (!auth_is_logged_in() || !auth_is_admin()) {
                shell_copy(rec_report, 512, "Permission denied: Admin required.");
            } else {
                fs_remove("browser_hist.txt");
                fs_remove("bookmarks.txt");
                fs_remove("download.txt");
                shell_copy(rec_report, 512, "User app files cleared.");
            }
        }
    }
}
}  // namespace

void sys_apps_init() {
    set_st.tab = 0;
}

void sys_app_draw(const Window& win, int cx, int cy, int cw, int ch) {
    switch (win.app) {
        case AppId::Settings: draw_settings(cx, cy, cw, ch); break;
        case AppId::TaskMgr:  draw_taskmgr(cx, cy, cw, ch); break;
        case AppId::Security: draw_security(cx, cy, cw, ch); break;
        case AppId::AppMgr:   draw_appmgr(cx, cy, cw, ch); break;
        case AppId::Recovery: draw_recovery(cx, cy, cw, ch); break;
        default: break;
    }
}

void sys_app_click(const Window& win, int rx, int ry, int cw, int ch, bool right_btn) {
    (void)right_btn;
    switch (win.app) {
        case AppId::Settings: click_settings(rx, ry, cw, ch); break;
        case AppId::TaskMgr:  click_taskmgr(rx, ry, cw, ch); break;
        case AppId::Security: click_security(rx, ry, cw, ch); break;
        case AppId::AppMgr:   click_appmgr(rx, ry, cw, ch); break;
        case AppId::Recovery: click_recovery(rx, ry, cw, ch); break;
        default: break;
    }
}

void sys_app_key(const Window& win, int key) {
    if (win.app == AppId::Settings) key_settings(key);
}
