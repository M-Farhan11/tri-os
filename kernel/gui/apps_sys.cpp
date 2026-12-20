#include "desktop.h"
#include "asmlib.h"
#include "ata.h"
#include "audio.h"
#include "auth.h"
#include "console.h"
#include "cpu.h"
#include "elf.h"
#include "firewall.h"
#include "integrity.h"
#include "kstat.h"
#include "fb.h"
#include "heap.h"
#include "klog.h"
#include "mouse.h"
#include "net.h"
#include "pmm.h"
#include "prodcons.h"
#include "ramfs.h"
#include "rtc.h"
#include "shell.h"
#include "task.h"
#include "ui.h"
#include "vmm.h"

namespace {
// ============================================================================
// 6. SETTINGS (Windows 11 Home Dashboard + Live System Categories)
// ============================================================================
const char* const settings_tabs[12] = {
    "Display", "Sound", "Keyboard", "Mouse", "Network",
    "Accounts", "Date & Time", "Storage", "Privacy", "Security", "About", "Home"
};

const int SET_SIDE_ORDER[12] = {11, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
const IconId SET_ICONS[12] = {
    IconId::ImageViewer, IconId::Audio, IconId::Assistant, IconId::Settings,
    IconId::Net, IconId::User, IconId::Settings, IconId::MyPC,
    IconId::Lock, IconId::Security, IconId::Diagnostics, IconId::AppMgr
};

struct SettingsState {
    int tab;
    char search[24];
    char new_user[24];
    char new_pass[24];
    int focus;  // 1 = new_user, 2 = new_pass, 3 = search
    char last_key_info[40];
    char msg[64];
} set_st = {};

int collect_settings_nav(int* out_idx, int cap) {
    int n = 0;
    for (int i = 0; i < 12 && n < cap; i++) {
        int idx = SET_SIDE_ORDER[i];
        if (ui_contains_ci(settings_tabs[idx], set_st.search)) out_idx[n++] = idx;
    }
    return n;
}

void draw_settings(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    int side_w = 172;
    gfx_fill_rect(cx, cy, side_w, ch, t.surface);
    gfx_fill_rect(cx + side_w, cy, 1, ch, t.border);

    // User profile badge
    gfx_draw_icon(cx + 12, cy + 12, 24, IconId::User);
    gfx_draw_text(cx + 44, cy + 10, auth_username(), t.text, 14);
    gfx_draw_text(cx + 44, cy + 26, auth_is_admin() ? "Administrator" : "Local Account", t.text_muted, 15);
    ui_box(cx + 8, cy + 52, side_w - 16, 24, set_st.search, set_st.focus == 3, false, "Find a setting");

    int nav[12];
    int nnav = collect_settings_nav(nav, 12);
    for (int i = 0; i < nnav; i++) {
        int ny = cy + 84 + i * 28;
        if (ny + 26 > cy + ch) break;
        ui_nav_item(cx + 6, ny, side_w - 12, 26, SET_ICONS[nav[i]], settings_tabs[nav[i]], nav[i] == set_st.tab);
    }

    int px = cx + side_w + 14, py = cy + 12, pw = cw - side_w - 26;
    gfx_draw_text_2x(px, py, settings_tabs[set_st.tab], t.text);
    int y = py + 42;

    if (set_st.tab == 11) {  // Home Overview Dashboard (Windows 11 Settings Home)
        // Top device banner
        static const uint32_t WCOLORS[4][2] = {
            {0xFF0A1428, 0xFF1E3A8A}, {0xFF0F2027, 0xFF2C5364},
            {0xFF1E293B, 0xFF312E81}, {0xFF2C001E, 0xFF772953}
        };
        int wp = gfx_wallpaper();
        gfx_round_rect(px, y, 56, 36, 3, WCOLORS[wp][0], t.border_focus);
        gfx_fill_rect(px + 2, y + 18, 52, 16, WCOLORS[wp][1]);
        gfx_draw_text(px + 66, y + 2, "TriOS PC", t.text);
        gfx_draw_text(px + 66, y + 20, "x86 Paged / Bochs VBE 1024x768", t.text_muted);
        NetStats ns = net_stats();
        gfx_draw_icon(px + pw - 144, y + 2, 16, IconId::Net);
        gfx_draw_text(px + pw - 122, y + 2, ns.nic_ready ? "e1000 Online" : "Offline", t.text);
        const IntegrityReport& ir = integrity_last();
        bool int_ok = ir.manifest && ir.boot_ok && ir.kernel_ok && ir.runtime_ok;
        gfx_draw_text(px + pw - 144, y + 20, int_ok ? "Integrity: OK" : "Check Security",
                      int_ok ? t.success : t.warning);

        int gy = y + 48, col_w = (pw - 10) / 2;
        int rx_col = px + col_w + 10;

        // Card 1: Recommended settings
        gfx_round_rect(px, gy, col_w, 148, 4, t.surface_alt, t.border);
        gfx_draw_text(px + 12, gy + 10, "Recommended settings", t.text);
        gfx_draw_text(px + 12, gy + 28, "Commonly used controls", t.text_muted);
        const char* const rec_lbl[3] = {"Display & Theme", "Sound & Volume", "Network & e1000"};
        const IconId rec_ic[3] = {IconId::ImageViewer, IconId::Audio, IconId::Net};
        for (int i = 0; i < 3; i++) {
            int rrow = gy + 52 + i * 30;
            bool hov = ui_in(ui_cursor_x, ui_cursor_y, px + 8, rrow, col_w - 16, 26);
            gfx_round_rect(px + 8, rrow, col_w - 16, 26, 3, hov ? t.surface_hover : t.surface, t.border);
            gfx_draw_icon(px + 14, rrow + 5, 16, rec_ic[i]);
            gfx_draw_text(px + 36, rrow + 5, rec_lbl[i], t.text);
            gfx_draw_text(px + col_w - 22, rrow + 5, ">", t.text_muted);
        }

        // Card 2: Security & Session quick toggles
        int sy2 = gy + 158;
        gfx_round_rect(px, sy2, col_w, 146, 4, t.surface_alt, t.border);
        gfx_draw_text(px + 12, sy2 + 10, "Security & Session", t.text);
        gfx_draw_text(px + 12, sy2 + 38, "Firewall Filter", t.text);
        ui_toggle(px + col_w - 48, sy2 + 37, fw_enabled());
        gfx_draw_text(px + 12, sy2 + 68, "Idle Auto-Lock", t.text);
        ui_toggle(px + col_w - 48, sy2 + 67, desktop_autolock_minutes() > 0);
        ui_btn(px + 12, sy2 + 106, col_w - 24, 26, "Open Security Center", true);

        // Card 3: Storage & RAM
        gfx_round_rect(rx_col, gy, col_w, 148, 4, t.surface_alt, t.border);
        gfx_draw_text(rx_col + 12, gy + 10, "Storage & Memory", t.text);
        uint32_t du = fs_disk_used_sectors(), dtot = fs_disk_total_sectors();
        int dpct = dtot ? static_cast<int>((du * 100u) / dtot) : 0;
        char dline[32]; int dlp = 0;
        ui_fmt_s(dline, dlp, 32, "Disk: "); ui_fmt_u(dline, dlp, 32, du / 2);
        ui_fmt_s(dline, dlp, 32, "/"); ui_fmt_u(dline, dlp, 32, dtot / 2); ui_fmt_s(dline, dlp, 32, " KB");
        gfx_draw_text(rx_col + 12, gy + 32, dline, t.text_muted);
        ui_bar(rx_col + 12, gy + 50, col_w - 24, 12, dpct, t.accent);
        PmmStats ps = pmm_stats();
        int rpct = ps.total_frames ? static_cast<int>((ps.used_frames * 100u) / ps.total_frames) : 0;
        gfx_draw_text(rx_col + 12, gy + 70, "Physical RAM", t.text_muted);
        ui_bar(rx_col + 12, gy + 88, col_w - 24, 12, rpct, t.success);
        ui_btn(rx_col + 12, gy + 112, col_w - 24, 24, "Manage Storage >");

        // Card 4: Personalize your device
        gfx_round_rect(rx_col, sy2, col_w, 146, 4, t.surface_alt, t.border);
        gfx_draw_text(rx_col + 12, sy2 + 10, "Personalize your device", t.text);
        int sw_w = (col_w - 36) / 4;
        for (int i = 0; i < 4; i++) {
            int sx = rx_col + 12 + i * (sw_w + 4);
            gfx_round_rect(sx, sy2 + 34, sw_w, 38, 3, WCOLORS[i][0], wp == i ? t.border_focus : t.border);
            gfx_fill_rect(sx + 2, sy2 + 52, sw_w - 4, 18, WCOLORS[i][1]);
        }
        ui_btn(rx_col + 12, sy2 + 82, (col_w - 30) / 2, 24, "Dark", t.dark);
        ui_btn(rx_col + 18 + (col_w - 30) / 2, sy2 + 82, (col_w - 30) / 2, 24, "Light", !t.dark);
        ui_btn(rx_col + 12, sy2 + 112, col_w - 24, 24, "More Personalization >");
    } else if (set_st.tab == 0) {  // Display
        gfx_draw_text(px, y, "Theme:", t.text_muted);
        ui_btn(px + 86, y - 4, 84, 26, "Dark", gfx_theme().dark);
        ui_btn(px + 178, y - 4, 84, 26, "Light", !gfx_theme().dark);
        y += 38;
        gfx_draw_text(px, y, "Wallpaper:", t.text_muted);
        ui_btn(px + 86, y - 4, 68, 26, "Indigo", gfx_wallpaper() == 0);
        ui_btn(px + 160, y - 4, 68, 26, "Teal", gfx_wallpaper() == 1);
        ui_btn(px + 234, y - 4, 68, 26, "Slate", gfx_wallpaper() == 2);
        ui_btn(px + 308, y - 4, 72, 26, "Ubuntu", gfx_wallpaper() == 3);
        y += 38;
        gfx_draw_text(px, y, "Accent:", t.text_muted);
        ui_btn(px + 86, y - 4, 68, 26, "Blue", t.accent == 0xFF0078D4);
        ui_btn(px + 160, y - 4, 68, 26, "Orange", t.accent == 0xFFE95420);
        ui_btn(px + 234, y - 4, 68, 26, "Green", t.accent == 0xFF10B981);
        ui_btn(px + 308, y - 4, 72, 26, "Violet", t.accent == 0xFF8B5CF6);
        y += 42;
        gfx_draw_text(px, y, "Display: Bochs VBE 1024x768 32-bit Linear Framebuffer", t.text);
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
        gfx_draw_text(px, y + 20, set_st.last_key_info[0] ? set_st.last_key_info : "Press a key to test input", t.accent);
        // Shortcut table: Change captures the next key combo (Esc cancels).
        for (int i = 0; i < desktop_shortcut_count(); i++) {
            int ry = y + 46 + i * 24;
            char combo[24];
            desktop_key_name(desktop_shortcut_key(i), combo, sizeof(combo));
            gfx_draw_text(px, ry + 4, desktop_shortcut_name(i), t.text);
            gfx_draw_text(px + 190, ry + 4, desktop_shortcut_capturing() == i ? "press keys..." : combo,
                          desktop_shortcut_capturing() == i ? t.accent : t.text_muted);
            ui_btn(px + 330, ry, 72, 22, "Change");
        }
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
    (void)ch;
    int side_w = 172;
    set_st.focus = 0;
    if (ui_in(rx, ry, 8, 52, side_w - 16, 24)) { set_st.focus = 3; return; }
    int nav[12];
    int nnav = collect_settings_nav(nav, 12);
    for (int i = 0; i < nnav; i++) {
        if (ui_in(rx, ry, 6, 84 + i * 28, side_w - 12, 26)) { set_st.tab = nav[i]; return; }
    }
    int px = side_w + 14, y = 54, pw = cw - side_w - 26;
    if (set_st.tab == 11) {
        int gy = y + 48, col_w = (pw - 10) / 2;
        int rx_col = px + col_w + 10, sy2 = gy + 158;
        const int rec_tab[3] = {0, 1, 4};
        for (int i = 0; i < 3; i++) {
            if (ui_in(rx, ry, px + 8, gy + 52 + i * 30, col_w - 16, 26)) { set_st.tab = rec_tab[i]; return; }
        }
        if (ui_in(rx, ry, px + col_w - 48, sy2 + 37, 36, 18)) {
            bool ok = fw_set_enabled(!fw_enabled());
            shell_copy(set_st.msg, 64, ok ? (fw_enabled() ? "Firewall enabled" : "Firewall disabled") : "Admin required");
            return;
        }
        if (ui_in(rx, ry, px + col_w - 48, sy2 + 67, 36, 18)) {
            desktop_set_autolock_minutes(desktop_autolock_minutes() > 0 ? 0 : 10);
            shell_copy(set_st.msg, 64, desktop_autolock_minutes() ? "Auto-lock: 10m" : "Auto-lock: Off");
            return;
        }
        if (ui_in(rx, ry, px + 12, sy2 + 106, col_w - 24, 26)) { desktop_open_app(AppId::Security); return; }
        if (ui_in(rx, ry, rx_col + 12, gy + 112, col_w - 24, 24)) { set_st.tab = 7; return; }
        int sw_w = (col_w - 36) / 4;
        for (int i = 0; i < 4; i++) {
            if (ui_in(rx, ry, rx_col + 12 + i * (sw_w + 4), sy2 + 34, sw_w, 38)) { gfx_set_wallpaper(i); return; }
        }
        if (ui_in(rx, ry, rx_col + 12, sy2 + 82, (col_w - 30) / 2, 24)) { gfx_set_dark(true); return; }
        if (ui_in(rx, ry, rx_col + 18 + (col_w - 30) / 2, sy2 + 82, (col_w - 30) / 2, 24)) { gfx_set_dark(false); return; }
        if (ui_in(rx, ry, rx_col + 12, sy2 + 112, col_w - 24, 24)) { set_st.tab = 0; return; }
        return;
    }
    if (set_st.tab == 2) {
        for (int i = 0; i < desktop_shortcut_count(); i++) {
            if (ui_in(rx, ry, px + 330, y + 46 + i * 24, 72, 22)) { desktop_shortcut_capture(i); return; }
        }
        return;
    }
    if (set_st.tab == 0) {
        if (ui_in(rx, ry, px + 86, y - 4, 84, 26)) gfx_set_dark(true);
        else if (ui_in(rx, ry, px + 178, y - 4, 84, 26)) gfx_set_dark(false);
        else if (ui_in(rx, ry, px + 86, y + 34, 68, 26)) gfx_set_wallpaper(0);
        else if (ui_in(rx, ry, px + 160, y + 34, 68, 26)) gfx_set_wallpaper(1);
        else if (ui_in(rx, ry, px + 234, y + 34, 68, 26)) gfx_set_wallpaper(2);
        else if (ui_in(rx, ry, px + 308, y + 34, 72, 26)) gfx_set_wallpaper(3);
        else if (ui_in(rx, ry, px + 86, y + 72, 68, 26)) gfx_set_accent(0xFF0078D4);
        else if (ui_in(rx, ry, px + 160, y + 72, 68, 26)) gfx_set_accent(0xFFE95420);
        else if (ui_in(rx, ry, px + 234, y + 72, 68, 26)) gfx_set_accent(0xFF10B981);
        else if (ui_in(rx, ry, px + 308, y + 72, 72, 26)) gfx_set_accent(0xFF8B5CF6);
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
    if (set_st.focus == 3) {
        ui_type_char(set_st.search, sizeof(set_st.search), key);
        return;
    }
    if (set_st.tab == 2) {
        int p = 0; ui_fmt_s(set_st.last_key_info, p, 40, "Last key: ");
        char kn[24];
        desktop_key_name(key, kn, sizeof(kn));
        ui_fmt_s(set_st.last_key_info, p, 40, kn);
    } else if (set_st.tab == 5) {
        if (set_st.focus == 1) ui_type_char(set_st.new_user, sizeof(set_st.new_user), key);
        else if (set_st.focus == 2) ui_type_char(set_st.new_pass, sizeof(set_st.new_pass), key);
    }
}

// ============================================================================
// 7. TASK MANAGER
// ============================================================================
const char* const TM_TABS[2] = {"Processes", "Sync"};
constexpr int TM_TOP = 32;  // the tab strip; tab content starts below it
int tm_tab = 0;
int tm_selected = -1;
char tm_msg[48] = "";

void draw_tm_processes(int cx, int cy, int cw, int ch) {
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
    gfx_draw_text(cx + 14, ty + 3, "PID  NAME          RING  STATE     TICKS   CPU%", t.text_muted);

    uint32_t total_ticks = 0;
    for (int id = 0; id < MAX_TASKS; id++) {
        const Task* tk = task_slot(id);
        if (tk) total_ticks += tk->ticks_used;
    }
    if (total_ticks == 0) total_ticks = 1;

    for (int id = 0; id < MAX_TASKS; id++) {
        const Task* tk = task_slot(id);
        int ry = ty + 24 + id * 22;
        if (!tk) continue;
        bool sel = (id == tm_selected);
        if (sel) gfx_fill_rect(cx + 8, ry, cw - 16, 20, t.accent);
        const char* st = (id == task_current()) ? "running"
                         : (tk->state == TaskState::Sleeping ? "sleeping"
                         : (tk->state == TaskState::Finished ? "finished"
                         : (tk->state == TaskState::Blocked ? "blocked" : "ready")));
        char row[80]; int rp = 0;
        ui_fmt_u(row, rp, 80, static_cast<uint32_t>(id)); ui_fmt_s(row, rp, 80, "    ");
        ui_fmt_s(row, rp, 80, tk->name);
        while (rp < 19) row[rp++] = ' ';
        row[rp++] = tk->user_mode ? '3' : '0';
        ui_fmt_s(row, rp, 80, "     ");
        ui_fmt_s(row, rp, 80, st);
        while (rp < 35) row[rp++] = ' ';
        ui_fmt_u(row, rp, 80, tk->ticks_used);
        while (rp < 43) row[rp++] = ' ';
        uint32_t pct = (tk->ticks_used * 100u) / total_ticks;
        ui_fmt_u(row, rp, 80, pct); ui_fmt_s(row, rp, 80, "%");
        gfx_draw_text(cx + 14, ry + 2, row, sel ? 0xFFFFFFFF : t.text);
    }

    ui_btn(cx + 10, cy + ch - 32, 96, 24, "End Task", false, true);
    ui_btn(cx + 114, cy + ch - 32, 110, 24, "Run ELF Demo", true);
    gfx_draw_text(cx + 232, cy + ch - 28, tm_msg, t.text_muted, (cw - 240) / FONT_W);
}

// Sync tab: the producer-consumer demo (kernel/task/prodcons.cpp) as it runs.
const char* tm_state_name(TaskState s) {
    switch (s) {
        case TaskState::Ready: return "ready";
        case TaskState::Sleeping: return "sleeping";
        case TaskState::Blocked: return "blocked";
        case TaskState::Finished: return "finished";
        default: return "free";
    }
}

void draw_tm_sync(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    ProdConsView view;
    prodcons_snapshot(view);
    const ProdCons& pc = view.pc;
    char line[80]; int lp = 0;

    // Buffer slots: filled ones in the accent color with the item number.
    gfx_draw_text(cx + 12, cy + 8, "Bounded buffer", t.text_muted);
    for (int i = 0; i < PC_SLOTS; i++) {
        int bx = cx + 12 + i * 76, by = cy + 28;
        bool used = pc.ready && prodcons_slot_used(pc, i);
        gfx_round_rect(bx, by, 64, 44, 3, used ? t.accent : t.surface, used ? t.accent : t.border);
        if (used) {
            lp = 0;
            ui_fmt_u(line, lp, 80, static_cast<uint32_t>(pc.buffer[i]));
            gfx_draw_text(bx + (64 - gfx_text_width(line)) / 2, by + 14, line, 0xFFFFFFFF, 7);
        }
        // Where the producer puts the next item (in) and the consumer takes the next one (out).
        const char* mark = !pc.ready ? "" : (i == pc.in && i == pc.out) ? "in/out" : i == pc.in ? "in" : i == pc.out ? "out" : "";
        gfx_draw_text(bx + (64 - gfx_text_width(mark)) / 2, by + 48, mark, t.text_muted);
    }
    int rx = cx + 400;
    lp = 0;
    ui_fmt_u(line, lp, 80, static_cast<uint32_t>(pc.count)); ui_fmt_s(line, lp, 80, "/");
    ui_fmt_u(line, lp, 80, PC_SLOTS); ui_fmt_s(line, lp, 80, " items");
    gfx_draw_text(rx, cy + 30, line, t.text);
    ui_bar(rx, cy + 52, cw - 412, 16, pc.count * 100 / PC_SLOTS, t.accent);

    lp = 0;
    ui_fmt_s(line, lp, 80, "Produced: "); ui_fmt_u(line, lp, 80, pc.produced);
    ui_fmt_s(line, lp, 80, "   Consumed: "); ui_fmt_u(line, lp, 80, pc.consumed);
    ui_fmt_s(line, lp, 80, "   Order errors: "); ui_fmt_u(line, lp, 80, pc.order_errors);
    gfx_draw_text(cx + 12, cy + 98, line, pc.order_errors ? t.danger : t.text, (cw - 24) / FONT_W);

    int ty = cy + 124;
    gfx_fill_rect(cx + 8, ty, cw - 16, 22, t.surface_alt);
    gfx_draw_text(cx + 14, ty + 3, "SEMAPHORE   VALUE   WAITING TASKS", t.text_muted);
    if (!pc.ready) {
        gfx_draw_text(cx + 14, ty + 30, "Not started yet: click Start Producer or Start Consumer.", t.text_muted,
                      (cw - 28) / FONT_W);
    } else {
        const Semaphore* sems[3] = {&pc.empty, &pc.full, &pc.mutex};
        for (int s = 0; s < 3; s++) {
            lp = 0;
            ui_fmt_s(line, lp, 80, sems[s]->name);
            while (lp < 12) line[lp++] = ' ';
            ui_fmt_u(line, lp, 80, static_cast<uint32_t>(sems[s]->value));
            while (lp < 20) line[lp++] = ' ';
            if (view.n_waiting[s] == 0) ui_fmt_s(line, lp, 80, "-");
            for (int j = 0; j < view.n_waiting[s]; j++) {
                if (j) ui_fmt_s(line, lp, 80, " ");
                ui_fmt_u(line, lp, 80, static_cast<uint32_t>(view.waiting[s][j]));
            }
            gfx_draw_text(cx + 14, ty + 26 + s * 22, line, t.text);
        }
    }

    const char* names[2] = {"Producer", "Consumer"};
    for (int r = 0; r < 2; r++) {
        lp = 0;
        ui_fmt_s(line, lp, 80, names[r]);
        while (lp < 12) line[lp++] = ' ';
        if (view.n_role[r] == 0) ui_fmt_s(line, lp, 80, "not running");
        for (int i = 0; i < view.n_role[r]; i++) {
            int id = view.role[r][i];
            ui_fmt_s(line, lp, 80, i ? ", task " : "task ");
            ui_fmt_u(line, lp, 80, static_cast<uint32_t>(id));
            ui_fmt_s(line, lp, 80, " (");
            ui_fmt_s(line, lp, 80, id == task_current() ? "running" : tm_state_name(view.state[id]));
            ui_fmt_s(line, lp, 80, ")");
        }
        gfx_draw_text(cx + 14, ty + 98 + r * 22, line, view.n_role[r] ? t.text : t.text_muted, (cw - 28) / FONT_W);
    }

    gfx_draw_text(cx + 12, cy + ch - 56, tm_msg, t.text_muted, (cw - 24) / FONT_W);
    ui_btn(cx + 10, cy + ch - 32, 120, 24, "Start Producer", true);
    ui_btn(cx + 138, cy + ch - 32, 120, 24, "Start Consumer", true);
    ui_btn(cx + 266, cy + ch - 32, 112, 24, "Stop Producer", false, true);
    ui_btn(cx + 386, cy + ch - 32, 112, 24, "Stop Consumer", false, true);
}

void draw_taskmgr(int cx, int cy, int cw, int ch) {
    for (int i = 0; i < 2; i++) ui_btn(cx + 8 + i * 100, cy + 6, 92, 24, TM_TABS[i], false, false, i == tm_tab);
    if (tm_tab == 0) draw_tm_processes(cx, cy + TM_TOP, cw, ch - TM_TOP);
    else draw_tm_sync(cx, cy + TM_TOP, cw, ch - TM_TOP);
}

// Start refuses a second copy of a role; Stop kills every task in it, so its on_kill cleanup runs.
void click_tm_sync(int rx, int ry, int ch) {
    if (ry < ch - 32 || ry >= ch - 8) return;
    int button = ui_in(rx, ry, 10, ch - 32, 120, 24) ? 0 : ui_in(rx, ry, 138, ch - 32, 120, 24) ? 1
               : ui_in(rx, ry, 266, ch - 32, 112, 24) ? 2 : ui_in(rx, ry, 386, ch - 32, 112, 24) ? 3 : -1;
    if (button < 0) return;
    int role = button % 2;
    const char* name = role == 0 ? "producer" : "consumer";
    ProdConsView view;
    prodcons_snapshot(view);
    int lp = 0;
    if (button < 2) {
        if (view.n_role[role] > 0) {
            ui_fmt_s(tm_msg, lp, 48, name); ui_fmt_s(tm_msg, lp, 48, " already running as task ");
            ui_fmt_u(tm_msg, lp, 48, static_cast<uint32_t>(view.role[role][0]));
            return;
        }
        int id = task_start(name, role == 0 ? producer_program : consumer_program);
        if (id < 0) { shell_copy(tm_msg, 48, "Cannot start: too many tasks"); return; }
        ui_fmt_s(tm_msg, lp, 48, "Started "); ui_fmt_s(tm_msg, lp, 48, name);
        ui_fmt_s(tm_msg, lp, 48, " as task "); ui_fmt_u(tm_msg, lp, 48, static_cast<uint32_t>(id));
        return;
    }
    if (view.n_role[role] == 0) {
        ui_fmt_s(tm_msg, lp, 48, name); ui_fmt_s(tm_msg, lp, 48, " is not running");
        return;
    }
    for (int i = 0; i < view.n_role[role]; i++) task_kill(view.role[role][i]);
    ui_fmt_s(tm_msg, lp, 48, "Stopped "); ui_fmt_s(tm_msg, lp, 48, name);
}

void click_taskmgr(int rx, int ry, int cw, int ch) {
    for (int i = 0; i < 2; i++) {
        if (ui_in(rx, ry, 8 + i * 100, 6, 92, 24)) {
            if (tm_tab != i) tm_msg[0] = '\0';
            tm_tab = i;
            return;
        }
    }
    ry -= TM_TOP;
    ch -= TM_TOP;
    if (tm_tab == 1) {
        click_tm_sync(rx, ry, ch);
        return;
    }
    (void)cw;
    if (ui_in(rx, ry, 10, ch - 32, 96, 24) && tm_selected >= 0) {
        KillStatus ks = task_kill(tm_selected);
        shell_copy(tm_msg, 48, ks == KillStatus::Ok ? "Task stopped"
                              : (ks == KillStatus::IsShell ? "Kernel shell protected" : "Not found"));
        return;
    }
    if (ui_in(rx, ry, 114, ch - 32, 110, 24)) {
        fs_mkdir("apps");
        console_set_sink([](char) {});
        shell_exec_line("mkelf apps/hello.elf");
        console_set_sink(nullptr);
        int tid = -1;
        ElfStatus st = elf_exec("apps/hello.elf", &tid);
        shell_copy(tm_msg, 48, st == ElfStatus::Ok ? "Started ELF task" : elf_message(st));
        return;
    }
    int ly = 78 + 24;
    if (ry >= ly && ry < ly + MAX_TASKS * 22) tm_selected = (ry - ly) / 22;
}

// ============================================================================
// 8. SECURITY CENTER, 9. APP MANAGER, 10. RECOVERY
// ============================================================================
// Security Center: every row reports the live state of a real kernel control; features that do not
// exist yet say NOT IMPLEMENTED instead of pretending (see SECURITY.md for threat models).
const char* const SEC_TABS[6] = {"Overview", "Integrity", "Firewall", "Events", "Accounts", "Roadmap"};

struct SecState {
    int tab, fw_sel, ev_scroll;
    char filter[24];
    char msg[64];
} sec = {};

enum class Pill { Active, Alert, Off, Missing };

void sec_row(int x, int& y, int w, const char* name, Pill pill, const char* detail) {
    const Theme& t = gfx_theme();
    const char* label = pill == Pill::Active ? "ACTIVE" : pill == Pill::Alert ? "ALERT" : pill == Pill::Off ? "OFF" : "NOT IMPLEMENTED";
    uint32_t col = pill == Pill::Active ? t.success : pill == Pill::Alert ? t.danger : pill == Pill::Off ? t.warning : t.text_muted;
    gfx_draw_text(x, y, name, t.text, 24);
    gfx_round_rect(x + 200, y - 2, 128, 20, 3, t.surface_alt, col);
    gfx_draw_text(x + 264 - gfx_text_width(label) / 2, y, label, col);
    gfx_draw_text(x + 340, y, detail, t.text_muted, (w - 344) / FONT_W);
    y += 26;
}

void fmt_time(char* out, int& p, int cap, const DateTime& d) {
    if (d.hour < 10) ui_fmt_s(out, p, cap, "0");
    ui_fmt_u(out, p, cap, d.hour); ui_fmt_s(out, p, cap, ":");
    if (d.minute < 10) ui_fmt_s(out, p, cap, "0");
    ui_fmt_u(out, p, cap, d.minute); ui_fmt_s(out, p, cap, ":");
    if (d.second < 10) ui_fmt_s(out, p, cap, "0");
    ui_fmt_u(out, p, cap, d.second);
}

void draw_security(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    gfx_fill_rect(cx + 4, cy + 4, 124, ch - 8, t.surface_alt);
    for (int i = 0; i < 6; i++) ui_btn(cx + 8, cy + 8 + i * 28, 116, 24, SEC_TABS[i], i == sec.tab);
    int px = cx + 140, py = cy + 12, pw = cw - 150;
    gfx_draw_text_2x(px, py, SEC_TABS[sec.tab], t.text);
    int y = py + 46;
    char b[64]; int p = 0;
    const IntegrityReport& ir = integrity_last();
    const FimReport& fr = fim_last();

    if (sec.tab == 0) {
        sec_row(px, y, pw, "Ring-3 isolation", Pill::Active, "Paging, U/S bits, per-task CR3");
        sec_row(px, y, pw, "Stack protection", Pill::Active, "Canaries + guard pages");
        sec_row(px, y, pw, "Password storage", Pill::Active, "PBKDF2-HMAC-SHA256, 16-byte salt");
        p = 0; ui_fmt_u(b, p, 64, kstats.login_fail); ui_fmt_s(b, p, 64, " failed logins this boot");
        sec_row(px, y, pw, "Login throttling", Pill::Active, b);
        p = 0; ui_fmt_u(b, p, 64, kstats.acl_denials); ui_fmt_s(b, p, 64, " denials this boot");
        sec_row(px, y, pw, "File ACLs", Pill::Active, b);
        sec_row(px, y, pw, "Measured boot", !ir.manifest ? Pill::Off : (ir.boot_ok && ir.kernel_ok && ir.runtime_ok) ? Pill::Active : Pill::Alert,
                !ir.manifest ? "No build manifest on disk" : (ir.boot_ok && ir.kernel_ok) ? "Boot + kernel match manifest" : "Mismatch: see Integrity");
        p = 0; ui_fmt_u(b, p, 64, kstats.fim_violations); ui_fmt_s(b, p, 64, " violations at last scan");
        sec_row(px, y, pw, "File integrity", !fr.has_baseline ? Pill::Off : kstats.fim_violations ? Pill::Alert : Pill::Active,
                fr.has_baseline ? b : "No baseline yet (Integrity tab)");
        int rules = 0;
        for (int i = 0; i < FW_MAX_RULES; i++) if (fw_rule(i)) rules++;
        p = 0; ui_fmt_u(b, p, 64, static_cast<uint32_t>(rules)); ui_fmt_s(b, p, 64, " rules, ");
        ui_fmt_u(b, p, 64, kstats.fw_blocked); ui_fmt_s(b, p, 64, " packets blocked");
        sec_row(px, y, pw, "Firewall", fw_enabled() ? Pill::Active : Pill::Off, b);
        p = 0;
        if (desktop_autolock_minutes()) { ui_fmt_u(b, p, 64, desktop_autolock_minutes()); ui_fmt_s(b, p, 64, " min idle -> lock"); }
        else ui_fmt_s(b, p, 64, "Disabled");
        sec_row(px, y, pw, "Session expiry", desktop_autolock_minutes() ? Pill::Active : Pill::Off, b);
        sec_row(px, y, pw, "Alex command approval", Pill::Active, "Changes need Allow click");
        sec_row(px, y, pw, "Disk encryption", Pill::Missing, "See Roadmap");
        sec_row(px, y, pw, "Signed updates", Pill::Missing, "See Roadmap");
    } else if (sec.tab == 1) {
        gfx_draw_text(px, y, "Measured boot (build manifest at LBA 1000, SHA-256)", t.text_muted); y += 24;
        sec_row(px, y, pw, "Manifest", ir.manifest ? Pill::Active : Pill::Off, ir.manifest ? "Found" : "Missing: rebuild with make");
        sec_row(px, y, pw, "Bootloader sectors", ir.boot_ok ? Pill::Active : Pill::Alert, ir.boot_ok ? "Match manifest" : "Mismatch");
        sec_row(px, y, pw, "Kernel code (load)", ir.kernel_ok ? Pill::Active : Pill::Alert, ir.kernel_ok ? "Match manifest" : "Mismatch");
        p = 0; ui_fmt_s(b, p, 64, ir.runtime_ok ? "Unchanged, checked " : "CHANGED, checked "); fmt_time(b, p, 64, ir.when);
        sec_row(px, y, pw, "Kernel code (now)", ir.runtime_ok ? Pill::Active : Pill::Alert, b);
        ui_btn(px, y, 120, 26, "Verify Now", true);
        y += 40;
        gfx_draw_text(px, y, "File integrity monitoring (system/, apps/)", t.text_muted); y += 24;
        p = 0;
        if (fr.has_baseline) {
            ui_fmt_u(b, p, 64, static_cast<uint32_t>(fr.checked)); ui_fmt_s(b, p, 64, " checked, ");
            ui_fmt_u(b, p, 64, static_cast<uint32_t>(fr.modified + fr.created + fr.deleted)); ui_fmt_s(b, p, 64, " changes at ");
            fmt_time(b, p, 64, fr.when);
        } else ui_fmt_s(b, p, 64, "Not scanned yet or no baseline");
        gfx_draw_text(px, y, b, fr.has_baseline && kstats.fim_violations ? t.danger : t.text); y += 22;
        for (int i = 0; i < fr.finding_count; i++, y += 18) gfx_draw_text(px + 8, y, fr.findings[i], t.danger, (pw - 12) / FONT_W);
        y += 6;
        ui_btn(px, y, 120, 26, "Scan Now", true);
        ui_btn(px + 128, y, 170, 26, "Accept as Baseline");
    } else if (sec.tab == 2) {
        ui_btn(px, y, 120, 26, fw_enabled() ? "Firewall: ON" : "Firewall: OFF", fw_enabled(), false, false);
        gfx_draw_text(px + 132, y + 5, "First match wins; default allow. Admin only.", t.text_muted);
        y += 36;
        gfx_fill_rect(px, y, pw, 22, t.surface_alt);
        gfx_draw_text(px + 6, y + 3, "#  ACTION DIR PROTO PORT   REMOTE IP        HITS", t.text_muted);
        y += 26;
        for (int i = 0; i < FW_MAX_RULES; i++) {
            const FwRule* r = fw_rule(i);
            if (!r) continue;
            if (sec.fw_sel == i) gfx_alpha_rect(px, y - 2, pw, 20, t.accent, 70);
            char row[80]; p = 0;
            ui_fmt_u(row, p, 80, static_cast<uint32_t>(i)); ui_fmt_s(row, p, 80, "  ");
            ui_fmt_s(row, p, 80, r->deny ? "deny   " : "allow  ");
            ui_fmt_s(row, p, 80, r->inbound ? "in  " : "out ");
            ui_fmt_s(row, p, 80, fw_proto_name(r->proto)); while (p < 21) row[p++] = ' ';
            if (r->port) ui_fmt_u(row, p, 80, r->port); else ui_fmt_s(row, p, 80, "any");
            while (p < 28) row[p++] = ' ';
            char ip[16]; net_format_ipv4(r->ip, ip, 16);
            ui_fmt_s(row, p, 80, r->ip ? ip : "any"); while (p < 45) row[p++] = ' ';
            ui_fmt_u(row, p, 80, r->hits);
            gfx_draw_text(px + 6, y, row, r->deny ? t.danger : t.success, (pw - 12) / FONT_W);
            y += 20;
        }
        y += 6;
        ui_btn(px, y, 150, 24, "Block inbound ping");
        ui_btn(px + 156, y, 150, 24, "Block outbound HTTP");
        ui_btn(px + 312, y, 110, 24, "Delete rule", false, true);
        y += 34;
        gfx_draw_text(px, y, "Recent network events", t.text_muted); y += 20;
        NetEvent ev[8];
        int n = fw_events(ev, 8);
        for (int i = 0; i < n; i++, y += 18) {
            char row[80]; p = 0;
            ui_fmt_u(row, p, 80, ev[i].tick / 100); ui_fmt_s(row, p, 80, "s  ");
            ui_fmt_s(row, p, 80, ev[i].blocked ? "BLOCKED " : "connect "); ui_fmt_s(row, p, 80, ev[i].inbound ? "in  " : "out ");
            ui_fmt_s(row, p, 80, fw_proto_name(ev[i].proto)); ui_fmt_s(row, p, 80, " ");
            char ip[16]; net_format_ipv4(ev[i].ip, ip, 16); ui_fmt_s(row, p, 80, ip);
            ui_fmt_s(row, p, 80, ":"); ui_fmt_u(row, p, 80, ev[i].port);
            gfx_draw_text(px + 6, y, row, ev[i].blocked ? t.danger : t.text, (pw - 12) / FONT_W);
        }
        if (!n) gfx_draw_text(px + 6, y, "No events yet", t.text_muted);
    } else if (sec.tab == 3) {
        gfx_draw_text(px, y + 4, "Search:", t.text_muted);
        ui_box(px + 64, y, 220, 24, sec.filter, true);
        const char* chips[4] = {"LOGIN", "DENIED", "FIM", "FIREWALL"};
        for (int i = 0; i < 4; i++) ui_btn(px + 292 + i * 74, y, 70, 24, chips[i], false, false, strcmp(sec.filter, chips[i]) == 0);
        ui_btn(px + pw - 60, y, 26, 24, "^");
        ui_btn(px + pw - 30, y, 26, 24, "v");
        audit_timeline(px, y + 34, pw, ch - (y - cy) - 46, sec.filter, sec.ev_scroll);
    } else if (sec.tab == 4) {
        for (int i = 0; i < AUTH_MAX_USERS; i++) {
            const UserAccount* u = auth_user_at(i);
            if (!u) continue;
            p = 0;
            ui_fmt_s(b, p, 64, "uid "); ui_fmt_u(b, p, 64, u->uid);
            ui_fmt_s(b, p, 64, u->is_admin ? ", administrator" : ", standard user");
            if (u->failed_attempts) { ui_fmt_s(b, p, 64, ", "); ui_fmt_u(b, p, 64, u->failed_attempts); ui_fmt_s(b, p, 64, " failed"); }
            sec_row(px, y, pw, u->username, Pill::Active, b);
        }
        y += 8;
        gfx_draw_text(px, y + 5, "Auto-lock after idle:", t.text_muted);
        const uint32_t opts[4] = {0, 5, 10, 30};
        const char* lbl[4] = {"Off", "5 min", "10 min", "30 min"};
        for (int i = 0; i < 4; i++) ui_btn(px + 176 + i * 74, y, 70, 24, lbl[i], false, false, desktop_autolock_minutes() == opts[i]);
        y += 36;
        ui_btn(px, y, 110, 26, "Lock Now", true);
        ui_btn(px + 118, y, 150, 26, "Manage Accounts");
    } else {
        sec_row(px, y, pw, "Disk encryption", Pill::Missing, "Needs AES-XTS sector layer");
        sec_row(px, y, pw, "Signed updates", Pill::Missing, "Needs Ed25519 + trusted key");
        sec_row(px, y, pw, "Secure Boot signature", Pill::Missing, "Manifest hashed, not signed");
        sec_row(px, y, pw, "KASLR", Pill::Missing, "Kernel fixed at 1 MB");
        sec_row(px, y, pw, "MAC / RBAC", Pill::Missing, "Owner/other ACLs + admin only");
        sec_row(px, y, pw, "App sandbox / capabilities", Pill::Missing, "ELF isolation only, no manifest");
        sec_row(px, y, pw, "Kernel modules", Pill::Missing, "Monolithic, no loader");
        y += 8;
        gfx_draw_text(px, y, "These are tracked in plan.md and SECURITY.md with threat models.", t.text_muted, (pw - 4) / FONT_W);
    }
    if (sec.msg[0]) gfx_draw_text(px, cy + ch - 22, sec.msg, t.accent, (pw - 4) / FONT_W);
}

void click_security(int rx, int ry, int cw, int ch) {
    for (int i = 0; i < 6; i++) {
        if (ui_in(rx, ry, 8, 8 + i * 28, 116, 24)) { sec.tab = i; sec.msg[0] = '\0'; return; }
    }
    int px = 140, y = 58, pw = cw - 150;
    if (sec.tab == 1) {
        if (ui_in(rx, ry, px, y + 24 + 4 * 26, 120, 26)) {
            integrity_verify();
            shell_copy(sec.msg, sizeof(sec.msg), integrity_last().runtime_ok ? "Kernel verified" : "Integrity alert logged");
            return;
        }
        int by = y + 24 + 4 * 26 + 40 + 24 + 22 + fim_last().finding_count * 18 + 6;
        if (ui_in(rx, ry, px, by, 120, 26)) {
            const FimReport& r = fim_scan();
            shell_copy(sec.msg, sizeof(sec.msg), !r.has_baseline ? "No baseline yet: click Accept as Baseline"
                                                 : kstats.fim_violations ? "Changes found and logged" : "No unauthorized changes");
        } else if (ui_in(rx, ry, px + 128, by, 170, 26)) {
            shell_copy(sec.msg, sizeof(sec.msg), fim_baseline() ? "Baseline recorded" : "Administrator required");
        }
    } else if (sec.tab == 2) {
        if (ui_in(rx, ry, px, y, 120, 26)) {
            if (!fw_set_enabled(!fw_enabled())) shell_copy(sec.msg, sizeof(sec.msg), "Administrator required");
            return;
        }
        int ry0 = y + 36 + 26;
        for (int i = 0; i < FW_MAX_RULES; i++) {
            if (!fw_rule(i)) continue;
            if (ui_in(rx, ry, px, ry0 - 2, pw, 20)) { sec.fw_sel = i; return; }
            ry0 += 20;
        }
        int by = ry0 + 6;
        FwRule r = {};
        r.deny = true;
        if (ui_in(rx, ry, px, by, 150, 24)) { r.inbound = true; r.proto = FW_ICMP; }
        else if (ui_in(rx, ry, px + 156, by, 150, 24)) { r.proto = FW_TCP; r.port = 80; }
        else if (ui_in(rx, ry, px + 312, by, 110, 24)) {
            shell_copy(sec.msg, sizeof(sec.msg), fw_remove(sec.fw_sel) ? "Rule removed" : "Select a rule (admin only)");
            return;
        } else return;
        shell_copy(sec.msg, sizeof(sec.msg), fw_add(r) ? "Rule added" : "Administrator required or table full");
    } else if (sec.tab == 3) {
        const char* chips[4] = {"LOGIN", "DENIED", "FIM", "FIREWALL"};
        for (int i = 0; i < 4; i++) {
            if (ui_in(rx, ry, px + 292 + i * 74, y, 70, 24)) {
                shell_copy(sec.filter, sizeof(sec.filter), strcmp(sec.filter, chips[i]) == 0 ? "" : chips[i]);
                sec.ev_scroll = 0;
                return;
            }
        }
        if (ui_in(rx, ry, px + pw - 60, y, 26, 24)) sec.ev_scroll += 5;
        if (ui_in(rx, ry, px + pw - 30, y, 26, 24)) sec.ev_scroll = sec.ev_scroll > 5 ? sec.ev_scroll - 5 : 0;
    } else if (sec.tab == 4) {
        int n = 0;
        for (int i = 0; i < AUTH_MAX_USERS; i++) if (auth_user_at(i)) n++;
        int oy = y + n * 26 + 8;
        const uint32_t opts[4] = {0, 5, 10, 30};
        for (int i = 0; i < 4; i++) {
            if (ui_in(rx, ry, px + 176 + i * 74, oy, 70, 24)) { desktop_set_autolock_minutes(opts[i]); return; }
        }
        if (ui_in(rx, ry, px, oy + 36, 110, 26)) auth_lock();
        else if (ui_in(rx, ry, px + 118, oy + 36, 150, 26)) desktop_open_settings_tab(5);
    }
    (void)ch;
}

void key_security(int key) {
    if (sec.tab == 3) { ui_type_char(sec.filter, sizeof(sec.filter), key); sec.ev_scroll = 0; }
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
// ============================================================================
// 11. IMAGE VIEWER & SCREENSHOT HELPER (.bmp Viewer from TRFS v2)
// ============================================================================
struct ImgState {
    char path[FS_MAX_NAME + 1];
    char status[64];
    bool focus_path;
} img_st = {};

inline uint16_t bmp_u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t bmp_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

void seed_sample_bmp() {
    if (fs_find("pics/trios.bmp")) return;
    fs_mkdir("pics");
    const uint32_t w = 32, h = 32, stride = w * 3;
    uint8_t bmp[54 + stride * h];
    memset(bmp, 0, sizeof(bmp));
    bmp[0] = 'B'; bmp[1] = 'M';
    uint32_t fsz = sizeof(bmp);
    memcpy(bmp + 2, &fsz, 4);
    bmp[10] = 54; bmp[14] = 40;
    memcpy(bmp + 18, &w, 4);
    memcpy(bmp + 22, &h, 4);
    bmp[26] = 1; bmp[28] = 24;
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            uint8_t* px = bmp + 54 + (h - 1 - y) * stride + x * 3;
            bool border = (x < 2 || y < 2 || x >= 30 || y >= 30);
            bool cross = ((x >= 13 && x <= 18 && y >= 7 && y <= 24) || (y >= 13 && y <= 18 && x >= 7 && x <= 24));
            px[0] = border ? 0xF6 : (cross ? 0xFF : static_cast<uint8_t>(40 + y * 4));
            px[1] = border ? 0x82 : (cross ? 0xFF : static_cast<uint8_t>(24 + x * 3));
            px[2] = border ? 0x3B : (cross ? 0xFF : 0x1E);
        }
    }
    fs_write("pics/trios.bmp", reinterpret_cast<const char*>(bmp), sizeof(bmp));
}

void draw_imageviewer(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    ui_box(cx + 8, cy + 8, cw - 232, 24, img_st.path, img_st.focus_path);
    ui_btn(cx + cw - 218, cy + 8, 58, 24, "Open");
    ui_btn(cx + cw - 154, cy + 8, 146, 24, "Capture Screen", true);

    int vx = cx + 8, vy = cy + 40, vw = cw - 16, vh = ch - 72;
    gfx_round_rect(vx, vy, vw, vh, 3, t.surface_alt, t.border);

    const File* f = fs_find(img_st.path);
    if (!f || f->is_dir || !f->data || f->size < 54) {
        gfx_draw_text(vx + 16, vy + 20, "No BMP loaded. Enter path above or click 'Capture Screen'.", t.text_muted);
    } else if (!fs_can_read(f)) {
        gfx_draw_text(vx + 16, vy + 20, "Permission denied reading image file.", t.danger);
    } else {
        const uint8_t* raw = reinterpret_cast<const uint8_t*>(f->data);
        if (raw[0] != 'B' || raw[1] != 'M' || bmp_u16(raw + 28) != 24) {
            gfx_draw_text(vx + 16, vy + 20, "Unsupported format (only uncompressed 24-bit BMP supported).", t.danger);
        } else {
            uint32_t off = bmp_u32(raw + 10);
            int32_t bw = static_cast<int32_t>(bmp_u32(raw + 18));
            int32_t bh = static_cast<int32_t>(bmp_u32(raw + 22));
            bool top_down = (bh < 0);
            if (bh < 0) bh = -bh;
            uint32_t row_bytes = (static_cast<uint32_t>(bw) * 3u + 3u) & ~3u;
            if (bw <= 0 || bh <= 0 || bw > 640 || bh > 480 ||
                off >= f->size || row_bytes * static_cast<uint32_t>(bh) > f->size - off) {
                gfx_draw_text(vx + 16, vy + 20, "Invalid or truncated BMP dimensions.", t.danger);
            } else {
                int dst_w = vw - 16, dst_h = vh - 16;
                int draw_w = bw, draw_h = bh;
                if (draw_w * 3 <= dst_w && draw_h * 3 <= dst_h) { draw_w *= 3; draw_h *= 3; }
                else if (draw_w * 2 <= dst_w && draw_h * 2 <= dst_h) { draw_w *= 2; draw_h *= 2; }
                else {
                    if (draw_w > dst_w) { draw_h = (draw_h * dst_w) / draw_w; draw_w = dst_w; }
                    if (draw_h > dst_h) { draw_w = (draw_w * dst_h) / draw_h; draw_h = dst_h; }
                }
                int ox = vx + (vw - draw_w) / 2, oy = vy + (vh - draw_h) / 2;
                for (int dy = 0; dy < draw_h; dy++) {
                    int sy = (dy * bh) / draw_h;
                    int file_row = top_down ? sy : (bh - 1 - sy);
                    const uint8_t* rp = raw + off + static_cast<uint32_t>(file_row) * row_bytes;
                    for (int dx = 0; dx < draw_w; dx++) {
                        int sx = (dx * bw) / draw_w;
                        uint32_t col = 0xFF000000u | (rp[sx * 3 + 2] << 16) | (rp[sx * 3 + 1] << 8) | rp[sx * 3 + 0];
                        gfx_put_pixel(ox + dx, oy + dy, col);
                    }
                }
                char info[48]; int ip = 0;
                ui_fmt_u(info, ip, 48, static_cast<uint32_t>(bw)); ui_fmt_s(info, ip, 48, "x");
                ui_fmt_u(info, ip, 48, static_cast<uint32_t>(bh)); ui_fmt_s(info, ip, 48, " 24bpp BMP");
                shell_copy(img_st.status, sizeof(img_st.status), info);
            }
        }
    }
    gfx_draw_text(cx + 10, cy + ch - 22, img_st.status, t.text_muted);
}

void click_imageviewer(int rx, int ry, int cw, int ch) {
    (void)ch;
    img_st.focus_path = false;
    if (ui_in(rx, ry, 8, 8, cw - 232, 24)) { img_st.focus_path = true; return; }
    if (ui_in(rx, ry, cw - 218, 8, 58, 24)) {
        shell_copy(img_st.status, sizeof(img_st.status), fs_find(img_st.path) ? "Loaded" : "File not found");
        return;
    }
    if (ui_in(rx, ry, cw - 154, 8, 146, 24)) {
        char sp[FS_MAX_NAME + 1];
        if (desktop_take_screenshot(sp, sizeof(sp))) {
            shell_copy(img_st.path, sizeof(img_st.path), sp);
            shell_copy(img_st.status, sizeof(img_st.status), "Captured desktop screenshot");
        } else {
            shell_copy(img_st.status, sizeof(img_st.status), "Screenshot failed (disk/limit)");
        }
    }
}
}  // namespace

bool sys_app_set_tab(AppId app, const char* tab) {
    if (app == AppId::Settings) {
        int i = ui_tab_lookup(settings_tabs, 12, tab);
        if (i < 0) return false;
        set_st.tab = i;
        set_st.focus = 0;
        return true;
    }
    if (app == AppId::Security) {
        int i = ui_tab_lookup(SEC_TABS, 6, tab);
        if (i < 0) return false;
        sec.tab = i;
        sec.msg[0] = '\0';
        return true;
    }
    if (app == AppId::TaskMgr) {
        int i = ui_tab_lookup(TM_TABS, 2, tab);
        if (i < 0) return false;
        tm_tab = i;
        tm_msg[0] = '\0';
        return true;
    }
    return false;
}

const char* sys_app_tab(AppId app) {
    if (app == AppId::Settings) return settings_tabs[set_st.tab];
    if (app == AppId::Security) return SEC_TABS[sec.tab];
    if (app == AppId::TaskMgr) return TM_TABS[tm_tab];
    return "";
}

void desktop_open_image_file(const char* path) {
    shell_copy(img_st.path, sizeof(img_st.path), path ? path : "pics/trios.bmp");
    desktop_open_app(AppId::ImageViewer);
}

void sys_settings_select(int tab) {
    if (tab >= 0 && tab < 12) { set_st.tab = tab; set_st.focus = 0; }
}

void sys_apps_init() {
    set_st.tab = 11;  // Home dashboard by default
    seed_sample_bmp();
    shell_copy(img_st.path, sizeof(img_st.path), "pics/trios.bmp");
}

void sys_app_draw(const Window& win, int cx, int cy, int cw, int ch) {
    switch (win.app) {
        case AppId::Settings:    draw_settings(cx, cy, cw, ch); break;
        case AppId::TaskMgr:     draw_taskmgr(cx, cy, cw, ch); break;
        case AppId::Security:    draw_security(cx, cy, cw, ch); break;
        case AppId::AppMgr:      draw_appmgr(cx, cy, cw, ch); break;
        case AppId::Recovery:    draw_recovery(cx, cy, cw, ch); break;
        case AppId::ImageViewer: draw_imageviewer(cx, cy, cw, ch); break;
        default: break;
    }
}

void sys_app_click(const Window& win, int rx, int ry, int cw, int ch, bool right_btn) {
    (void)right_btn;
    switch (win.app) {
        case AppId::Settings:    click_settings(rx, ry, cw, ch); break;
        case AppId::TaskMgr:     click_taskmgr(rx, ry, cw, ch); break;
        case AppId::Security:    click_security(rx, ry, cw, ch); break;
        case AppId::AppMgr:      click_appmgr(rx, ry, cw, ch); break;
        case AppId::Recovery:    click_recovery(rx, ry, cw, ch); break;
        case AppId::ImageViewer: click_imageviewer(rx, ry, cw, ch); break;
        default: break;
    }
}

void sys_app_key(const Window& win, int key) {
    if (win.app == AppId::Settings) key_settings(key);
    else if (win.app == AppId::Security) key_security(key);
    else if (win.app == AppId::ImageViewer && img_st.focus_path) ui_type_char(img_st.path, sizeof(img_st.path), key);
}
