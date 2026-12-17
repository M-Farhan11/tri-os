#include "desktop.h"
#include "asmlib.h"
#include "audio.h"
#include "auth.h"
#include "console.h"
#include "cpu.h"
#include "fb.h"
#include "keyboard.h"
#include "clipboard.h"
#include "kstat.h"
#include "mouse.h"
#include "net.h"
#include "pmm.h"
#include "ports.h"
#include "ramfs.h"
#include "rtc.h"
#include "serial.h"
#include "shell.h"
#include "timer.h"
#include "ui.h"
#include "vga.h"

void sys_settings_select(int tab);

namespace {
struct AppMeta {
    AppId id;
    const char* name;
    IconId icon;
    int def_w, def_h;
};

// Short keys used by Alex and the shell; order matches AppId.
const char* const APP_KEYS[static_cast<int>(AppId::Count)] = {
    "mypc", "terminal", "browser", "settings", "taskmgr", "security", "appmgr", "editor",
    "calc", "recovery", "viewer", "alex", "diag"};

const AppMeta APP_META[static_cast<int>(AppId::Count)] = {
    {AppId::MyPC,        "My PC",           IconId::MyPC,        720, 460},
    {AppId::Terminal,    "Terminal",        IconId::Terminal,    680, 420},
    {AppId::Browser,     "Browser",         IconId::Browser,     760, 480},
    {AppId::Settings,    "Settings",        IconId::Settings,    700, 520},
    {AppId::TaskMgr,     "Task Manager",    IconId::TaskMgr,     600, 390},
    {AppId::Security,    "Security Center", IconId::Security,    780, 520},
    {AppId::AppMgr,      "App Manager",     IconId::AppMgr,      520, 320},
    {AppId::Editor,      "Text Editor",     IconId::Editor,      620, 400},
    {AppId::Calc,        "Calculator",      IconId::Calc,        300, 300},
    {AppId::Recovery,    "Recovery",        IconId::Recovery,    600, 380},
    {AppId::ImageViewer, "Image Viewer",    IconId::ImageViewer, 580, 420},
    {AppId::Assistant,   "Alex",            IconId::Assistant,   540, 400},
    {AppId::Diagnostics, "Diagnostics",     IconId::Diagnostics, 780, 520},
};

constexpr int NUM_APPS = static_cast<int>(AppId::Count);

struct DesktopIcon {
    AppId app;
    int x, y;
};

struct Notification {
    bool used;
    char title[28];
    char body[60];
    uint8_t hour, minute;
};

DesktopIcon icons[NUM_APPS];
Window windows[MAX_WINDOWS];
int next_z = 1;
int recent_apps[4] = {0, 1, 2, 3};

Notification notifs[6];
int unread_notifs = 0;

bool start_open = false;
bool start_all_apps = false;
bool start_power_open = false;
bool search_open = false;
bool notif_open = false;
bool calendar_open = false;
bool ctx_open = false;
int ctx_x = 0, ctx_y = 0;

char start_query[32] = "";
char search_query[32] = "";
char login_user[24] = "admin";
char login_pass[24] = "";
char login_err[64] = "";

int selected_icon = -1;
uint32_t last_icon_click = 0;
int drag_icon = -1, drag_off_x = 0, drag_off_y = 0;
int drag_win = -1, win_off_x = 0, win_off_y = 0;
int resize_win = -1, res_start_x = 0, res_start_y = 0, res_base_w = 0, res_base_h = 0;
uint32_t shot_seq = 1;
bool exit_to_cli = false;
int cur_desk = 0;
bool clip_open = false;

// Drag-and-drop state: offered on press, active once the pointer travels 8 px.
char drag_path[FS_MAX_NAME + 1] = "";
int drag_src = -1, drag_sx = 0, drag_sy = 0;
bool drag_active = false;

struct Shortcut { const char* name; int key; };
Shortcut shortcuts[] = {
    {"Start menu", KEY_SUPER},
    {"Search", KEY_CTRL | ' '},
    {"Switch window", KEY_ALT | '\t'},
    {"Snap window left", KEY_ALT | KEY_LEFT},
    {"Snap window right", KEY_ALT | KEY_RIGHT},
    {"Maximize / restore", KEY_ALT | KEY_UP},
    {"Minimize window", KEY_ALT | KEY_DOWN},
    {"Close window", KEY_CTRL | 'w'},
    {"Next desktop", KEY_CTRL | KEY_ALT | KEY_RIGHT},
    {"Previous desktop", KEY_CTRL | KEY_ALT | KEY_LEFT},
    {"Lock screen", KEY_CTRL | KEY_ALT | 'l'},
    {"Open Terminal", KEY_CTRL | KEY_ALT | 't'},
    {"Open Alex", KEY_CTRL | KEY_ALT | 'a'},
    {"Open Diagnostics", KEY_CTRL | KEY_ALT | 'd'},
    {"Take screenshot", KEY_CTRL | KEY_ALT | 's'},
    {"Clipboard history", KEY_CTRL | KEY_ALT | 'v'},
};
constexpr int NUM_SHORTCUTS = sizeof(shortcuts) / sizeof(shortcuts[0]);
int capture_idx = -1;
uint32_t autolock_minutes = 10;
uint32_t last_input_tick = 0;
bool recovery_standalone = false;

constexpr int TITLE_H = 28;

void serial_line(const char* s) {
    while (s && *s) serial_putc(*s++);
}

void os_poweroff() { outw(0x604, 0x2000); cpu_halt(); }
void os_reboot() {
    cpu_disable_interrupts();
    while (inb(0x64) & 2) {}
    outb(0x64, 0xFE);
    cpu_halt();
}

bool on_desk(const Window& w) { return w.used && w.desk == cur_desk; }
bool visible(const Window& w) { return on_desk(w) && !w.minimized; }

int top_window_index() {
    int best = -1, best_z = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (visible(windows[i]) && windows[i].z_order > best_z) {
            best_z = windows[i].z_order;
            best = i;
        }
    }
    return best;
}

void focus_window(int idx) {
    if (idx < 0 || idx >= MAX_WINDOWS || !windows[idx].used) return;
    windows[idx].minimized = false;
    windows[idx].z_order = ++next_z;
}

void push_recent(AppId app) {
    int id = static_cast<int>(app);
    for (int i = 0; i < 4; i++) {
        if (recent_apps[i] == id) {
            for (int j = i; j > 0; j--) recent_apps[j] = recent_apps[j - 1];
            recent_apps[0] = id;
            return;
        }
    }
    for (int j = 3; j > 0; j--) recent_apps[j] = recent_apps[j - 1];
    recent_apps[0] = id;
}

void close_overlays() {
    start_open = start_power_open = search_open = notif_open = calendar_open = ctx_open = clip_open = false;
}

void init_icons() {
    for (int i = 0; i < NUM_APPS; i++) {
        int col = i / 6, row = i % 6;
        icons[i].app = static_cast<AppId>(i);
        icons[i].x = 20 + col * 92;
        icons[i].y = 20 + row * 96;
    }
}

void save_geometry(Window& w) {
    if (w.maximized || w.snapped) return;
    w.saved_x = w.x; w.saved_y = w.y; w.saved_w = w.w; w.saved_h = w.h;
}

void restore_geometry(Window& w) {
    w.x = w.saved_x; w.y = w.saved_y; w.w = w.saved_w; w.h = w.saved_h;
    w.maximized = w.snapped = false;
}

void toggle_maximize(Window& w) {
    if (w.maximized) { restore_geometry(w); return; }
    save_geometry(w);
    w.x = 0; w.y = 0; w.w = fb_width(); w.h = fb_height() - TASKBAR_H;
    w.maximized = true; w.snapped = false;
}

void snap(Window& w, bool right) {
    save_geometry(w);
    int half = fb_width() / 2;
    w.x = right ? half : 0; w.y = 0; w.w = half; w.h = fb_height() - TASKBAR_H;
    w.snapped = true; w.maximized = false;
}

void switch_desk(int d) {
    cur_desk = (d % DESKTOPS + DESKTOPS) % DESKTOPS;
    close_overlays();
}

void cycle_windows() {  // Alt+Tab: raise the window that has been at the back longest
    int pick = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (on_desk(windows[i]) && (pick < 0 || windows[i].z_order < windows[pick].z_order)) pick = i;
    }
    if (pick >= 0) focus_window(pick);
}

void draw_auth_screen(bool is_lock) {
    const Theme& t = gfx_theme();
    gfx_draw_wallpaper();
    if (is_lock) gfx_alpha_rect(0, 0, fb_width(), fb_height(), 0xFF000000, 150);

    // Top-center Ubuntu/Windows-style RTC clock & date on Login/Lock screen
    DateTime dt = rtc_now();
    char topclk[16]; int tcp = 0;
    if (dt.hour < 10) ui_fmt_s(topclk, tcp, 16, "0"); ui_fmt_u(topclk, tcp, 16, dt.hour); ui_fmt_s(topclk, tcp, 16, ":");
    if (dt.minute < 10) ui_fmt_s(topclk, tcp, 16, "0"); ui_fmt_u(topclk, tcp, 16, dt.minute);
    gfx_draw_text_2x(fb_width() / 2 - 40, 44, topclk, 0xFFFFFFFF);
    char topdt[24]; int tdp = 0;
    ui_fmt_u(topdt, tdp, 24, dt.year); ui_fmt_s(topdt, tdp, 24, "-");
    if (dt.month < 10) ui_fmt_s(topdt, tdp, 24, "0"); ui_fmt_u(topdt, tdp, 24, dt.month); ui_fmt_s(topdt, tdp, 24, "-");
    if (dt.day < 10) ui_fmt_s(topdt, tdp, 24, "0"); ui_fmt_u(topdt, tdp, 24, dt.day);
    gfx_draw_text(fb_width() / 2 - gfx_text_width(topdt) / 2, 82, topdt, 0xFFE2E8F0);

    int cw = 380, ch = is_lock ? 250 : 326;
    int cx = (fb_width() - cw) / 2, cy = (fb_height() - ch) / 2 + 12;
    gfx_shadow_rect(cx, cy, cw, ch);
    gfx_round_rect(cx, cy, cw, ch, 6, t.surface, t.border);

    gfx_draw_icon(cx + cw / 2 - 16, cy + 20, 32, is_lock ? IconId::Lock : IconId::User);
    gfx_draw_text_2x(cx + cw / 2 - 44, cy + 62, is_lock ? "Locked" : "TriOS", t.text);

    int y = cy + 104;
    if (!is_lock) {
        int ux = cx + 24;
        for (int i = 0; i < AUTH_MAX_USERS && ux < cx + cw - 90; i++) {
            const UserAccount* u = auth_user_at(i);
            if (!u) continue;
            ui_btn(ux, y, 82, 24, u->username, strcmp(login_user, u->username) == 0);
            ux += 88;
        }
        y += 34;
    } else {
        gfx_draw_text(cx + 24, y, auth_username(), t.accent);
        y += 26;
    }

    gfx_draw_text(cx + 24, y, "Password:", t.text_muted);
    ui_box(cx + 24, y + 20, cw - 48, 28, login_pass, true, true);
    ui_btn(cx + 24, y + 58, cw - 48, 30, is_lock ? "Unlock Session" : "Sign In", true);

    if (login_err[0]) {
        gfx_draw_text(cx + 24, y + 96, login_err, t.danger, (cw - 48) / FONT_W);
    } else if (!is_lock) {
        gfx_draw_text(cx + 24, y + 96, "Default: admin / trios  or  guest / guest", t.text_muted);
    }

    if (!is_lock) {
        ui_btn(cx + 24, cy + ch - 42, 100, 26, "Recovery");
        ui_btn(cx + 140, cy + ch - 42, 100, 26, "Restart");
        ui_btn(cx + 256, cy + ch - 42, 100, 26, "Power Off", false, true);
        gfx_draw_text(fb_width() / 2 - 120, fb_height() - 32,
                      net_stats().link_up ? "e1000 Network: Online  |  Virtual QEMU"
                                          : "e1000 Network: Offline |  Virtual QEMU",
                      0xFFCBD5E1);
    }
}

void submit_auth(bool is_lock) {
    uint32_t wait_s = 0;
    if (is_lock) {
        if (auth_unlock(login_pass, &wait_s)) {
            login_pass[0] = '\0';
            login_err[0] = '\0';
            serial_line("desktop: unlock ok\n");
        } else {
            int p = 0;
            ui_fmt_s(login_err, p, 64, wait_s ? "Locked out. Wait " : "Incorrect password");
            if (wait_s) { ui_fmt_u(login_err, p, 64, wait_s); ui_fmt_s(login_err, p, 64, "s"); }
        }
        return;
    }
    LoginResult res = auth_login(login_user, login_pass, &wait_s);
    if (res == LoginResult::Ok) {
        login_pass[0] = '\0';
        login_err[0] = '\0';
        serial_line("desktop: login ok\n");
        desktop_notify("Session Started", auth_username());
    } else if (res == LoginResult::Throttled) {
        int p = 0; ui_fmt_s(login_err, p, 64, "Too many attempts. Wait ");
        ui_fmt_u(login_err, p, 64, wait_s); ui_fmt_s(login_err, p, 64, "s");
    } else {
        shell_copy(login_err, sizeof(login_err), "Invalid username or password");
    }
}

void draw_desktop_icons() {
    for (int i = 0; i < NUM_APPS; i++) {
        int ix = icons[i].x, iy = icons[i].y;
        const Theme& t = gfx_theme();
        const AppMeta& m = APP_META[static_cast<int>(icons[i].app)];
        bool hov = ui_in(ui_cursor_x, ui_cursor_y, ix - 4, iy - 4, 82, 76);
        if (i == selected_icon || hov) {
            gfx_alpha_rect(ix - 4, iy - 4, 82, 76, t.accent, i == selected_icon ? 90 : 40);
            gfx_stroke_rect(ix - 4, iy - 4, 82, 76, i == selected_icon ? t.border_focus : t.border);
        }
        gfx_draw_icon(ix + 21, iy + 6, 32, m.icon);
        const char* sp = nullptr;
        for (const char* p = m.name; *p; p++) if (*p == ' ') { sp = p; break; }
        if (sp && gfx_text_width(m.name) > 80) {
            char line1[16], line2[16];
            int n1 = static_cast<int>(sp - m.name);
            if (n1 > 15) n1 = 15;
            memcpy(line1, m.name, static_cast<size_t>(n1));
            line1[n1] = '\0';
            shell_copy(line2, sizeof(line2), sp + 1);
            int tx1 = ix + 37 - gfx_text_width(line1) / 2;
            int tx2 = ix + 37 - gfx_text_width(line2) / 2;
            gfx_draw_text(tx1 + 1, iy + 43, line1, 0xFF000000);
            gfx_draw_text(tx1, iy + 42, line1, 0xFFFFFFFF);
            gfx_draw_text(tx2 + 1, iy + 58, line2, 0xFF000000);
            gfx_draw_text(tx2, iy + 57, line2, 0xFFFFFFFF);
        } else {
            int tw = gfx_text_width(m.name);
            int tx = ix + 37 - tw / 2;
            if (tx < ix - 2) tx = ix - 2;
            gfx_draw_text(tx + 1, iy + 45, m.name, 0xFF000000);
            gfx_draw_text(tx, iy + 44, m.name, 0xFFFFFFFF);
        }
    }
}

void draw_windows() {
    const Theme& t = gfx_theme();
    int top = top_window_index();
    int order[MAX_WINDOWS], count = 0;
    for (int i = 0; i < MAX_WINDOWS; i++) if (visible(windows[i])) order[count++] = i;
    for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
            if (windows[order[j]].z_order < windows[order[i]].z_order) {
                int tmp = order[i]; order[i] = order[j]; order[j] = tmp;
            }
        }
    }

    for (int k = 0; k < count; k++) {
        const Window& w = windows[order[k]];
        bool focused = (order[k] == top);
        gfx_shadow_rect(w.x, w.y, w.w, w.h);
        gfx_round_rect(w.x, w.y, w.w, w.h, 4, t.surface, focused ? t.border_focus : t.border);
        gfx_fill_rect(w.x + 1, w.y + 1, w.w - 2, TITLE_H, focused ? t.title_active : t.title_inactive);
        gfx_draw_icon(w.x + 8, w.y + 6, 16, APP_META[static_cast<int>(w.app)].icon);
        gfx_draw_text(w.x + 30, w.y + 6, w.title, t.text);

        // Window controls: Minimize, Maximize, Close
        ui_btn(w.x + w.w - 84, w.y + 4, 24, 20, "_");
        ui_btn(w.x + w.w - 56, w.y + 4, 24, 20, "[]");
        ui_btn(w.x + w.w - 28, w.y + 4, 24, 20, "X", false, true);

        int cx = w.x + 1, cy = w.y + TITLE_H + 1, cw = w.w - 2, ch = w.h - TITLE_H - 2;
        gfx_set_clip(cx, cy, cw, ch);
        app_draw(w, cx, cy, cw, ch);
        gfx_reset_clip();

        if (!w.maximized) {
            int gx = w.x + w.w - 12, gy = w.y + w.h - 12;
            for (int d = 0; d < 3; d++) {
                gfx_fill_rect(gx + d * 3, gy + 9 - d * 3, 2, 2, t.text_muted);
            }
        }
    }
}

constexpr int DOCK_X = 240;
constexpr int PINNED_X = 488;  // after Start (36), Search pill (128), and Alex (66)
constexpr int EXTRA_X = 682;
constexpr int EXTRA_END = 762;
constexpr AppId PINNED_APPS[5] = {
    AppId::MyPC, AppId::Terminal, AppId::Browser, AppId::Settings, AppId::ImageViewer
};

bool is_pinned_app(AppId a) {
    for (int i = 0; i < 5; i++) if (PINNED_APPS[i] == a) return true;
    return false;
}

int find_desk_win(AppId a) {
    int best = -1, bz = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (on_desk(windows[i]) && windows[i].app == a && windows[i].z_order > bz) {
            best = i; bz = windows[i].z_order;
        }
    }
    return best;
}

void toggle_or_open_app(AppId a) {
    int wi = find_desk_win(a);
    if (wi < 0) { desktop_open_app(a); return; }
    if (wi == top_window_index() && !windows[wi].minimized) windows[wi].minimized = true;
    else focus_window(wi);
}

void draw_win11_logo(int x, int y, int s) {
    int half = (s - 2) / 2;
    gfx_fill_rect(x, y, half, half, 0xFF60CDFF);
    gfx_fill_rect(x + half + 2, y, half, half, 0xFF38BDF8);
    gfx_fill_rect(x, y + half + 2, half, half, 0xFF0078D4);
    gfx_fill_rect(x + half + 2, y + half + 2, half, half, 0xFF005A9E);
}

void draw_taskbar() {
    const Theme& t = gfx_theme();
    int w = fb_width(), h = fb_height(), ty = h - TASKBAR_H;
    gfx_alpha_rect(0, ty, w, TASKBAR_H, t.taskbar, 232);
    gfx_fill_rect(0, ty, w, 1, t.taskbar_border);

    // Left Telemetry Cluster (QEMU Net & PMM free RAM -> opens Diagnostics)
    bool lhov = ui_in(ui_cursor_x, ui_cursor_y, 8, ty + 7, 152, 34);
    if (lhov) gfx_round_rect(8, ty + 7, 152, 34, 4, t.surface_hover, t.border);
    gfx_fill_rect(14, ty + 15, 6, 6, net_stats().nic_ready ? t.success : t.warning);
    char l1[24]; int lp = 0;
    PmmStats ps = pmm_stats();
    ui_fmt_s(l1, lp, 24, "TriOS "); ui_fmt_u(l1, lp, 24, ps.free_frames * 4 / 1024); ui_fmt_s(l1, lp, 24, "MB");
    gfx_draw_text(26, ty + 9, l1, t.text, 15);
    gfx_draw_text(26, ty + 24, net_stats().nic_ready ? "e1000 Connected" : "Local Offline", t.text_muted, 15);

    // Centered App Dock
    bool shov = ui_in(ui_cursor_x, ui_cursor_y, DOCK_X, ty + 8, 36, 32);
    if (start_open || shov) gfx_round_rect(DOCK_X, ty + 8, 36, 32, 4, t.surface_hover, start_open ? t.border_focus : 0);
    draw_win11_logo(DOCK_X + 9, ty + 15, 18);

    // Search pill
    bool bhov = ui_in(ui_cursor_x, ui_cursor_y, 282, ty + 8, 128, 32);
    gfx_round_rect(282, ty + 8, 128, 32, 6, (search_open || bhov) ? t.surface_hover : t.surface_alt,
                   search_open ? t.border_focus : t.border);
    gfx_draw_icon(294, ty + 16, 16, IconId::Search);
    gfx_draw_text(318, ty + 16, "Search", t.text_muted);

    // Alex assistant icon/pill with real bridge status strip
    const char* badge = alex_badge();
    bool ahov = ui_in(ui_cursor_x, ui_cursor_y, 416, ty + 8, 66, 32);
    gfx_round_rect(416, ty + 8, 66, 32, 4, ahov ? t.surface_hover : t.surface_alt, t.border);
    gfx_draw_icon(423, ty + 16, 16, IconId::Assistant);
    gfx_draw_text(443, ty + 16, "Alex", t.text);
    gfx_fill_rect(426, ty + 42, 46, 2, badge[5] == 'O' ? t.text_muted : badge[5] == 'R' ? t.accent : t.success);

    // Pinned quick-launch icons with active running indicators
    int top = top_window_index();
    int x = PINNED_X;
    for (int p = 0; p < 5; p++) {
        int wi = find_desk_win(PINNED_APPS[p]);
        bool is_open = (wi >= 0);
        bool is_top = (is_open && wi == top && !windows[wi].minimized);
        bool hov = ui_in(ui_cursor_x, ui_cursor_y, x, ty + 8, 34, 32);
        if (is_top || hov) {
            gfx_round_rect(x, ty + 8, 34, 32, 4, is_top ? t.surface_alt : t.surface_hover, hov ? t.border_focus : 0);
        }
        gfx_draw_icon(x + 7, ty + 13, 20, APP_META[static_cast<int>(PINNED_APPS[p])].icon);
        if (is_open) gfx_fill_rect(x + (is_top ? 9 : 13), ty + 42, is_top ? 16 : 8, is_top ? 3 : 2, is_top ? t.accent : t.text_muted);
        x += 38;
    }

    // Running unpinned windows on current desktop
    int rx = EXTRA_X;
    for (int i = 0; i < MAX_WINDOWS && rx + 34 <= EXTRA_END; i++) {
        if (!on_desk(windows[i]) || is_pinned_app(windows[i].app)) continue;
        bool is_top = (i == top && !windows[i].minimized);
        bool hov = ui_in(ui_cursor_x, ui_cursor_y, rx, ty + 8, 34, 32);
        if (is_top || hov) gfx_round_rect(rx, ty + 8, 34, 32, 4, is_top ? t.surface_alt : t.surface_hover, 0);
        gfx_draw_icon(rx + 7, ty + 13, 20, APP_META[static_cast<int>(windows[i].app)].icon);
        gfx_fill_rect(rx + (is_top ? 9 : 13), ty + 42, is_top ? 16 : 8, is_top ? 3 : 2, is_top ? t.accent : t.text_muted);
        rx += 38;
    }

    // Right System Tray
    char dk[8]; int dp = 0;
    ui_fmt_s(dk, dp, 8, "Desk "); ui_fmt_u(dk, dp, 8, static_cast<uint32_t>(cur_desk + 1));
    ui_btn(w - 254, ty + 8, 60, 32, dk);

    gfx_round_rect(w - 190, ty + 8, 24, 32, 3, t.surface_alt, net_stats().nic_ready ? t.border_focus : t.border);
    gfx_draw_icon(w - 187, ty + 15, 18, IconId::Net);

    gfx_round_rect(w - 162, ty + 8, 24, 32, 3, t.surface_alt, audio_is_muted() ? t.danger : t.border);
    gfx_draw_icon(w - 159, ty + 15, 18, IconId::Audio);

    bool sh_hov = ui_in(ui_cursor_x, ui_cursor_y, w - 134, ty + 8, 24, 32);
    gfx_round_rect(w - 134, ty + 8, 24, 32, 3, sh_hov ? t.surface_hover : t.surface_alt, sh_hov ? t.border_focus : t.border);
    gfx_draw_icon(w - 131, ty + 15, 18, IconId::Screenshot);

    gfx_round_rect(w - 106, ty + 8, 32, 32, 3, t.surface_alt, notif_open ? t.border_focus : t.border);
    gfx_draw_icon(w - 103, ty + 15, 18, IconId::Bell);
    if (unread_notifs > 0) {
        char nb[4]; int np = 0; ui_fmt_u(nb, np, 4, static_cast<uint32_t>(unread_notifs));
        gfx_draw_text(w - 84, ty + 15, nb, t.accent);
    }

    DateTime dt = rtc_now();
    char clk[16]; int cp = 0;
    if (dt.hour < 10) ui_fmt_s(clk, cp, 16, "0"); ui_fmt_u(clk, cp, 16, dt.hour); ui_fmt_s(clk, cp, 16, ":");
    if (dt.minute < 10) ui_fmt_s(clk, cp, 16, "0"); ui_fmt_u(clk, cp, 16, dt.minute);
    char dstr[16]; int dpos = 0;
    if (dt.month < 10) ui_fmt_s(dstr, dpos, 16, "0"); ui_fmt_u(dstr, dpos, 16, dt.month); ui_fmt_s(dstr, dpos, 16, "/");
    if (dt.day < 10) ui_fmt_s(dstr, dpos, 16, "0"); ui_fmt_u(dstr, dpos, 16, dt.day);
    bool chov = ui_in(ui_cursor_x, ui_cursor_y, w - 72, ty + 6, 64, 36);
    if (calendar_open || chov) gfx_round_rect(w - 72, ty + 6, 64, 36, 4, t.surface_hover, calendar_open ? t.border_focus : 0);
    gfx_draw_text(w - 60, ty + 8, clk, t.text);
    gfx_draw_text(w - 60, ty + 24, dstr, t.text_muted);

    // Far-right Windows 11 Show Desktop sliver
    gfx_fill_rect(w - 6, ty + 8, 1, TASKBAR_H - 16, t.border);
    if (ui_in(ui_cursor_x, ui_cursor_y, w - 5, ty, 5, TASKBAR_H)) gfx_fill_rect(w - 5, ty + 1, 5, TASKBAR_H - 1, t.surface_hover);
}

int collect_start_apps(int* out, int cap) {
    int n = 0;
    for (int i = 0; i < NUM_APPS && n < cap; i++) {
        if (ui_contains_ci(APP_META[i].name, start_query)) out[n++] = i;
    }
    return n;
}

int collect_start_recent(const File** out, int cap) {
    int n = 0;
    for (int i = 0; i < FS_MAX_FILES && n < cap; i++) {
        const File* f = fs_slot(i);
        if (f && (!start_query[0] || ui_contains_ci(f->name, start_query))) out[n++] = f;
    }
    return n;
}

void draw_start_menu() {
    if (!start_open) return;
    const Theme& t = gfx_theme();
    int mw = 520, mh = 496;
    int mx = (fb_width() - mw) / 2, my = fb_height() - TASKBAR_H - mh - 8;
    gfx_shadow_rect(mx, my, mw, mh);
    gfx_round_rect(mx, my, mw, mh, 8, t.surface, t.border);

    // Search bar
    ui_box(mx + 22, my + 16, mw - 44, 28, start_query, true, false, "Search for apps, settings, and documents");

    // Pinned header + toggle
    gfx_draw_text(mx + 24, my + 53, start_all_apps ? "All Apps" : "Pinned", t.text);
    ui_btn(mx + mw - 110, my + 50, 88, 22, start_all_apps ? "< Pinned" : "All apps >");

    int hits[NUM_APPS];
    int nhits = collect_start_apps(hits, NUM_APPS);
    if (start_all_apps) {
        for (int i = 0; i < nhits && i < 14; i++) {
            int col = i % 2, row = i / 2;
            int bx = mx + 22 + col * 240, by = my + 82 + row * 48;
            bool hov = ui_in(ui_cursor_x, ui_cursor_y, bx, by, 232, 42);
            if (hov) gfx_round_rect(bx, by, 232, 42, 4, t.surface_hover, t.border);
            gfx_draw_icon(bx + 10, by + 9, 24, APP_META[hits[i]].icon);
            gfx_draw_text(bx + 42, by + 13, APP_META[hits[i]].name, t.text, 22);
        }
    } else {
        for (int i = 0; i < nhits && i < 12; i++) {
            int col = i % 6, row = i / 6;
            int bx = mx + 14 + col * 82, by = my + 82 + row * 68;
            bool hov = ui_in(ui_cursor_x, ui_cursor_y, bx, by, 80, 62);
            if (hov) gfx_round_rect(bx, by, 80, 62, 4, t.surface_hover, t.border);
            gfx_draw_icon(bx + 28, by + 6, 24, APP_META[hits[i]].icon);
            const char* nm = APP_META[hits[i]].name;
            int lw = gfx_text_width(nm);
            int sp_idx = -1;
            if (lw > 80) {
                for (int k = 0; nm[k]; k++) if (nm[k] == ' ') { sp_idx = k; break; }
            }
            if (sp_idx > 0) {
                char line1[16], line2[16]; int p1 = 0, p2 = 0;
                for (int k = 0; k < sp_idx && p1 < 15; k++) line1[p1++] = nm[k];
                line1[p1] = '\0';
                for (int k = sp_idx + 1; nm[k] && p2 < 15; k++) line2[p2++] = nm[k];
                line2[p2] = '\0';
                gfx_draw_text(bx + (80 - gfx_text_width(line1)) / 2, by + 32, line1, t.text, 10);
                gfx_draw_text(bx + (80 - gfx_text_width(line2)) / 2, by + 46, line2, t.text, 10);
            } else {
                gfx_draw_text(bx + (lw <= 80 ? (80 - lw) / 2 : 0), by + 37, nm, t.text, 10);
            }
        }

        // Recommended / Recent real files from TRFS
        gfx_draw_text(mx + 24, my + 226, "Recent", t.text);
        const File* rf[6];
        int nr = collect_start_recent(rf, 6);
        for (int i = 0; i < nr; i++) {
            int col = i % 2, row = i / 2;
            int rx = mx + 22 + col * 242, ry = my + 250 + row * 42;
            bool hov = ui_in(ui_cursor_x, ui_cursor_y, rx, ry, 234, 36);
            if (hov) gfx_round_rect(rx, ry, 234, 36, 4, t.surface_hover, t.border);
            IconId ic = rf[i]->is_dir ? IconId::Folder : IconId::File;
            gfx_draw_icon(rx + 8, ry + 6, 24, ic);
            gfx_draw_text(rx + 38, ry + 2, rf[i]->name, t.text, 22);
            char sz[20]; int sp = 0;
            if (rf[i]->is_dir) ui_fmt_s(sz, sp, 20, "Folder");
            else { ui_fmt_u(sz, sp, 20, rf[i]->size); ui_fmt_s(sz, sp, 20, " bytes"); }
            gfx_draw_text(rx + 38, ry + 18, sz, t.text_muted, 20);
        }
    }

    // Bottom Profile & Power footer
    gfx_fill_rect(mx + 1, my + mh - 50, mw - 2, 49, t.surface_alt);
    gfx_fill_rect(mx + 1, my + mh - 50, mw - 2, 1, t.border);
    gfx_draw_icon(mx + 18, my + mh - 37, 24, IconId::User);
    gfx_draw_text(mx + 48, my + mh - 33, auth_username(), t.text);
    ui_btn(mx + mw - 230, my + mh - 38, 62, 26, "Lock");
    ui_btn(mx + mw - 162, my + mh - 38, 68, 26, "Logout");
    ui_btn(mx + mw - 88,  my + mh - 38, 70, 26, "Power", false, false, start_power_open);

    if (start_power_open) {
        int px = mx + mw - 134, py = my + mh - 146;
        gfx_shadow_rect(px, py, 122, 92);
        gfx_round_rect(px, py, 122, 92, 6, t.surface, t.border_focus);
        ui_btn(px + 8, py + 6,  106, 24, "Recovery");
        ui_btn(px + 8, py + 34, 106, 24, "Restart");
        ui_btn(px + 8, py + 62, 106, 24, "Shut Down", false, true);
    }
}

struct SearchHit {
    int kind;  // 0=app, 1=file, 2=setting, 3=cmd
    int id;
    char label[48];
};

int collect_search_hits(SearchHit* hits, int cap) {
    int n = 0;
    for (int i = 0; i < NUM_APPS && n < cap; i++) {
        if (ui_contains_ci(APP_META[i].name, search_query)) {
            hits[n].kind = 0; hits[n].id = i;
            int p = 0; ui_fmt_s(hits[n].label, p, 48, "App: "); ui_fmt_s(hits[n].label, p, 48, APP_META[i].name);
            n++;
        }
    }
    for (int i = 0; i < FS_MAX_FILES && n < cap; i++) {
        const File* f = fs_slot(i);
        if (f && ui_contains_ci(f->name, search_query)) {
            hits[n].kind = 1; hits[n].id = i;
            int p = 0; ui_fmt_s(hits[n].label, p, 48, f->is_dir ? "Dir: /" : "File: /");
            ui_fmt_s(hits[n].label, p, 48, f->name);
            n++;
        }
    }
    const char* stabs[6] = {"Display", "Sound", "Keyboard", "Mouse", "Network", "Accounts"};
    for (int i = 0; i < 6 && n < cap; i++) {
        if (ui_contains_ci(stabs[i], search_query)) {
            hits[n].kind = 2; hits[n].id = i;
            int p = 0; ui_fmt_s(hits[n].label, p, 48, "Setting: "); ui_fmt_s(hits[n].label, p, 48, stabs[i]);
            n++;
        }
    }
    int gcnt = 0;
    const CommandGroup* const* grps = shell_groups(&gcnt);
    for (int g = 0; g < gcnt && n < cap; g++) {
        for (int c = 0; c < grps[g]->count && n < cap; c++) {
            if (ui_contains_ci(grps[g]->commands[c].name, search_query)) {
                hits[n].kind = 3; hits[n].id = (g << 8) | c;
                int p = 0; ui_fmt_s(hits[n].label, p, 48, "Cmd: ");
                ui_fmt_s(hits[n].label, p, 48, grps[g]->commands[c].name);
                n++;
            }
        }
    }
    return n;
}

void draw_global_search() {
    if (!search_open) return;
    const Theme& t = gfx_theme();
    int sw = 440, sh = 340, sx = 240, sy = fb_height() - TASKBAR_H - sh - 8;
    gfx_shadow_rect(sx, sy, sw, sh);
    gfx_round_rect(sx, sy, sw, sh, 6, t.surface, t.border_focus);
    gfx_draw_text(sx + 12, sy + 10, "Global Search (Apps, Files, Settings, Commands)", t.text_muted);
    ui_box(sx + 12, sy + 32, sw - 24, 28, search_query, true);

    SearchHit hits[10];
    int n = collect_search_hits(hits, 10);
    for (int i = 0; i < n; i++) {
        ui_btn(sx + 12, sy + 70 + i * 26, sw - 24, 22, hits[i].label);
    }
}

void draw_notifications_and_extras() {
    const Theme& t = gfx_theme();
    if (notif_open) {
        int nw = 300, nh = 280, nx = fb_width() - nw - 8, ny = fb_height() - TASKBAR_H - nh - 6;
        gfx_shadow_rect(nx, ny, nw, nh);
        gfx_round_rect(nx, ny, nw, nh, 6, t.surface, t.border);
        gfx_draw_text(nx + 12, ny + 10, "Notifications", t.text);
        ui_btn(nx + nw - 84, ny + 8, 74, 22, "Clear All");
        int shown = 0;
        for (int i = 0; i < 6; i++) {
            if (!notifs[i].used) continue;
            int ry = ny + 38 + shown * 38;
            gfx_round_rect(nx + 10, ry, nw - 20, 34, 3, t.surface_alt, t.border);
            gfx_draw_text(nx + 16, ry + 2, notifs[i].title, t.accent, 28);
            gfx_draw_text(nx + 16, ry + 18, notifs[i].body, t.text_muted, 32);
            shown++;
        }
        if (shown == 0) gfx_draw_text(nx + 14, ny + 56, "No notifications", t.text_muted);
    }
    if (calendar_open) {
        int cw = 220, ch = 120, cx = fb_width() - cw - 8, cy = fb_height() - TASKBAR_H - ch - 6;
        gfx_shadow_rect(cx, cy, cw, ch);
        gfx_round_rect(cx, cy, cw, ch, 6, t.surface, t.border);
        DateTime dt = rtc_now();
        char dstr[32]; int dp = 0;
        ui_fmt_u(dstr, dp, 32, dt.year); ui_fmt_s(dstr, dp, 32, "-");
        if (dt.month < 10) ui_fmt_s(dstr, dp, 32, "0"); ui_fmt_u(dstr, dp, 32, dt.month); ui_fmt_s(dstr, dp, 32, "-");
        if (dt.day < 10) ui_fmt_s(dstr, dp, 32, "0"); ui_fmt_u(dstr, dp, 32, dt.day);
        gfx_draw_text_2x(cx + 24, cy + 20, dstr, t.accent);
        gfx_draw_text(cx + 24, cy + 68, "CMOS Real-Time Clock", t.text_muted);
        gfx_draw_text(cx + 24, cy + 88, "Click Date & Time in Settings", t.text);
    }
    if (ctx_open) {
        int cw = 160, ch = 186;
        int x = ctx_x + cw > fb_width() ? fb_width() - cw - 4 : ctx_x;
        int y = ctx_y + ch > fb_height() - TASKBAR_H ? fb_height() - TASKBAR_H - ch - 4 : ctx_y;
        gfx_shadow_rect(x, y, cw, ch);
        gfx_round_rect(x, y, cw, ch, 4, t.surface, t.border);
        const char* items[6] = {"Open My PC", "Open Terminal", "New Folder", "Take Screenshot", "Personalize", "Lock Screen"};
        for (int i = 0; i < 6; i++) ui_btn(x + 6, y + 6 + i * 30, cw - 12, 24, items[i]);
    }
}

constexpr int CLIP_W = 380, CLIP_H = 300;

void draw_clipboard() {
    if (!clip_open) return;
    const Theme& t = gfx_theme();
    int x = (fb_width() - CLIP_W) / 2, y = fb_height() - TASKBAR_H - CLIP_H - 6;
    gfx_shadow_rect(x, y, CLIP_W, CLIP_H);
    gfx_round_rect(x, y, CLIP_W, CLIP_H, 6, t.surface, t.border_focus);
    gfx_draw_text(x + 12, y + 10, "Clipboard history", t.text);
    gfx_draw_text(x + 12, y + 30, "Click to copy again. Secrets are skipped.", t.text_muted, (CLIP_W - 24) / FONT_W);
    int n = clip_history_count();
    for (int i = 0; i < n && i < 6; i++) ui_btn(x + 12, y + 54 + i * 30, CLIP_W - 24, 26, clip_history_at(i));
    if (n == 0) gfx_draw_text(x + 12, y + 60, clip_retention() ? "Nothing copied yet" : "History is off", t.text_muted);
    gfx_draw_text(x + 12, y + CLIP_H - 28, "Keep:", t.text_muted);
    const int opts[3] = {0, 5, 10};
    const char* lbl[3] = {"Off", "5", "10"};
    for (int i = 0; i < 3; i++) ui_btn(x + 60 + i * 50, y + CLIP_H - 34, 44, 24, lbl[i], false, false, clip_retention() == opts[i]);
    ui_btn(x + CLIP_W - 118, y + CLIP_H - 34, 106, 24, "Clear", false, true);
}

bool click_clipboard(int ex, int ey) {
    int x = (fb_width() - CLIP_W) / 2, y = fb_height() - TASKBAR_H - CLIP_H - 6;
    if (!ui_in(ex, ey, x, y, CLIP_W, CLIP_H)) { clip_open = false; return false; }
    for (int i = 0; i < clip_history_count() && i < 6; i++) {
        if (ui_in(ex, ey, x + 12, y + 54 + i * 30, CLIP_W - 24, 26)) { clip_restore(i); clip_open = false; return true; }
    }
    const int opts[3] = {0, 5, 10};
    for (int i = 0; i < 3; i++) if (ui_in(ex, ey, x + 60 + i * 50, y + CLIP_H - 34, 44, 24)) clip_set_retention(opts[i]);
    if (ui_in(ex, ey, x + CLIP_W - 118, y + CLIP_H - 34, 106, 24)) clip_clear_history();
    return true;
}

void draw_drag_ghost() {
    if (!drag_active) return;
    const Theme& t = gfx_theme();
    const char* name = drag_path;
    for (const char* p = drag_path; *p; p++) if (*p == '/') name = p + 1;
    int w = gfx_text_width(name) + 36;
    gfx_alpha_rect(ui_cursor_x + 14, ui_cursor_y + 10, w, 26, t.surface, 220);
    gfx_stroke_rect(ui_cursor_x + 14, ui_cursor_y + 10, w, 26, t.border_focus);
    gfx_draw_icon(ui_cursor_x + 20, ui_cursor_y + 15, 16, IconId::File);
    gfx_draw_text(ui_cursor_x + 42, ui_cursor_y + 15, name, t.text);
}

void render_scene() {
    if (!auth_is_logged_in()) {
        if (recovery_standalone) {
            const Theme& t = gfx_theme();
            gfx_draw_wallpaper();
            int rw = 600, rh = 380;
            int rx = (fb_width() - rw) / 2, ry = (fb_height() - rh) / 2;
            gfx_shadow_rect(rx, ry, rw, rh);
            gfx_round_rect(rx, ry, rw, rh, 6, t.surface, t.border_focus);
            gfx_fill_rect(rx + 1, ry + 1, rw - 2, TITLE_H, t.title_active);
            gfx_draw_icon(rx + 6, ry + 6, 16, IconId::Recovery);
            gfx_draw_text(rx + 28, ry + 7, "Recovery Diagnostics (Read-Only)", t.text);
            ui_btn(rx + rw - 114, ry + 4, 108, 20, "Back to Login");
            Window rec_win{};
            rec_win.app = AppId::Recovery;
            app_draw(rec_win, rx + 1, ry + TITLE_H + 1, rw - 2, rh - TITLE_H - 2);
        } else {
            draw_auth_screen(false);
        }
    } else {
        gfx_draw_wallpaper();
        draw_desktop_icons();
        draw_windows();
        draw_taskbar();
        draw_start_menu();
        draw_global_search();
        draw_notifications_and_extras();
        draw_clipboard();
        draw_drag_ghost();
        if (auth_is_locked()) draw_auth_screen(true);
    }
}

// Cursor fast path: a plain mouse move redraws only the cursor (two 10x15 patches) instead of a
// full frame, which costs ~150 ms of host time under QEMU. The scene under the cursor is saved
// after every full render so it can be put back when the cursor leaves.
constexpr int CUR_W = 10, CUR_H = 15;  // gfx_draw_cursor covers x-1..x+8, y..y+14
uint32_t cursor_under[CUR_W * CUR_H];
int cursor_x = 0, cursor_y = 0;

void cursor_patch(bool save) {
    uint32_t* buf = fb_backbuffer();
    int w = fb_width(), h = fb_height();
    for (int r = 0; r < CUR_H; r++) {
        for (int c = 0; c < CUR_W; c++) {
            int px = cursor_x - 1 + c, py = cursor_y + r;
            if (px < 0 || py < 0 || px >= w || py >= h) continue;
            if (save) cursor_under[r * CUR_W + c] = buf[py * w + px];
            else buf[py * w + px] = cursor_under[r * CUR_W + c];
        }
    }
}

void move_cursor_only(int x, int y) {
    int ox = cursor_x, oy = cursor_y;
    cursor_patch(false);  // put the old spot back
    cursor_x = x; cursor_y = y;
    cursor_patch(true);
    gfx_reset_clip();
    gfx_draw_cursor(x, y);
    fb_present_rect(ox - 1, oy, CUR_W, CUR_H);
    fb_present_rect(x - 1, y, CUR_W, CUR_H);
}

void render_all() {
    MouseState ms = mouse_state();
    ui_set_cursor(ms.x, ms.y);
    render_scene();
    cursor_x = ms.x; cursor_y = ms.y;
    cursor_patch(true);
    gfx_draw_cursor(ms.x, ms.y);
}

void handle_mouse(const MouseEvent& ev) {
    if (!auth_is_logged_in() || auth_is_locked()) {
        bool is_lock = auth_is_locked();
        if (!(ev.pressed & 1)) return;
        if (!is_lock && recovery_standalone) {
            int rw = 600, rh = 380;
            int rx = (fb_width() - rw) / 2, ry = (fb_height() - rh) / 2;
            if (ui_in(ev.x, ev.y, rx + rw - 114, ry + 4, 108, 20)) {
                recovery_standalone = false;
                return;
            }
            if (ui_in(ev.x, ev.y, rx + 1, ry + TITLE_H + 1, rw - 2, rh - TITLE_H - 2)) {
                Window rec_win{};
                rec_win.app = AppId::Recovery;
                app_click(rec_win, ev.x - (rx + 1), ev.y - (ry + TITLE_H + 1), rw - 2, rh - TITLE_H - 2, false);
            }
            return;
        }
        int cw = 380, ch = is_lock ? 250 : 326;
        int cx = (fb_width() - cw) / 2, cy = (fb_height() - ch) / 2 + 12;
        int y = cy + 104;
        if (!is_lock) {
            int ux = cx + 24;
            for (int i = 0; i < AUTH_MAX_USERS && ux < cx + cw - 90; i++) {
                const UserAccount* u = auth_user_at(i);
                if (!u) continue;
                if (ui_in(ev.x, ev.y, ux, y, 82, 24)) {
                    shell_copy(login_user, sizeof(login_user), u->username);
                    login_err[0] = '\0';
                    return;
                }
                ux += 88;
            }
            y += 34;
        } else {
            y += 26;
        }
        if (ui_in(ev.x, ev.y, cx + 24, y + 58, cw - 48, 30)) { submit_auth(is_lock); return; }
        if (!is_lock) {
            if (ui_in(ev.x, ev.y, cx + 24, cy + ch - 42, 100, 26)) {
                recovery_standalone = true;
                serial_line("desktop: recovery mode\n");
                return;
            }
            if (ui_in(ev.x, ev.y, cx + 140, cy + ch - 42, 100, 26)) os_reboot();
            if (ui_in(ev.x, ev.y, cx + 256, cy + ch - 42, 100, 26)) os_poweroff();
        }
        return;
    }

    if (ev.released & 1) {
        // Edge snapping: release a dragged window at the left/right edge or the top.
        if (drag_win >= 0 && windows[drag_win].used && !windows[drag_win].maximized) {
            if (ev.x <= 2) snap(windows[drag_win], false);
            else if (ev.x >= fb_width() - 3) snap(windows[drag_win], true);
            else if (ev.y <= 2) toggle_maximize(windows[drag_win]);
        }
        if (drag_active) {
            int target = -1, tz = -1;
            for (int i = 0; i < MAX_WINDOWS; i++) {
                if (i != drag_src && visible(windows[i]) && windows[i].z_order > tz &&
                    ui_in(ev.x, ev.y, windows[i].x, windows[i].y, windows[i].w, windows[i].h)) {
                    target = i; tz = windows[i].z_order;
                }
            }
            if (target >= 0) { focus_window(target); app_drop(windows[target], drag_path); }
        }
        drag_active = false; drag_path[0] = '\0';
        drag_icon = -1; drag_win = -1; resize_win = -1;
    }
    if ((ev.buttons & 1) && drag_path[0] && !drag_active) {
        int dx = ev.x - drag_sx, dy = ev.y - drag_sy;
        if (dx * dx + dy * dy > 64) drag_active = true;
    }
    if (drag_active) return;
    if ((ev.buttons & 1) && resize_win >= 0 && windows[resize_win].used && !windows[resize_win].maximized) {
        int nw = res_base_w + (ev.x - res_start_x);
        int nh = res_base_h + (ev.y - res_start_y);
        if (nw < 320) nw = 320;
        if (nh < 220) nh = 220;
        if (windows[resize_win].x + nw > fb_width()) nw = fb_width() - windows[resize_win].x;
        if (windows[resize_win].y + nh > fb_height() - TASKBAR_H) nh = fb_height() - TASKBAR_H - windows[resize_win].y;
        windows[resize_win].w = nw;
        windows[resize_win].h = nh;
        return;
    }
    if ((ev.buttons & 1) && drag_win >= 0 && windows[drag_win].used && !windows[drag_win].maximized) {
        windows[drag_win].x = ev.x - win_off_x;
        windows[drag_win].y = ev.y - win_off_y;
        if (windows[drag_win].y < 0) windows[drag_win].y = 0;
        if (windows[drag_win].y > fb_height() - TASKBAR_H - 30) windows[drag_win].y = fb_height() - TASKBAR_H - 30;
        return;
    }
    if ((ev.buttons & 1) && drag_icon >= 0) {
        icons[drag_icon].x = ev.x - drag_off_x;
        icons[drag_icon].y = ev.y - drag_off_y;
        if (icons[drag_icon].x < 8) icons[drag_icon].x = 8;
        if (icons[drag_icon].y < 8) icons[drag_icon].y = 8;
        if (icons[drag_icon].y > fb_height() - TASKBAR_H - 72) icons[drag_icon].y = fb_height() - TASKBAR_H - 72;
        return;
    }

    if (!(ev.pressed & 3)) return;
    bool left = (ev.pressed & 1) != 0, right = (ev.pressed & 2) != 0;
    if (clip_open && left && click_clipboard(ev.x, ev.y)) return;

    // Context menu
    if (ctx_open && left) {
        int cw = 160, ch = 186;
        int x = ctx_x + cw > fb_width() ? fb_width() - cw - 4 : ctx_x;
        int y = ctx_y + ch > fb_height() - TASKBAR_H ? fb_height() - TASKBAR_H - ch - 4 : ctx_y;
        ctx_open = false;
        if (ui_in(ev.x, ev.y, x, y, cw, ch)) {
            int idx = (ev.y - y - 6) / 30;
            if (idx == 0) desktop_open_app(AppId::MyPC);
            else if (idx == 1) desktop_open_app(AppId::Terminal);
            else if (idx == 2) { fs_mkdir("NewFolder"); desktop_open_app(AppId::MyPC); }
            else if (idx == 3) {
                char sp[FS_MAX_NAME + 1];
                if (desktop_take_screenshot(sp, sizeof(sp))) desktop_open_image_file(sp);
            }
            else if (idx == 4) desktop_open_settings_tab(0);
            else if (idx == 5) { auth_lock(); serial_line("desktop: locked\n"); }
            return;
        }
    }

    // Start menu
    if (start_open && left) {
        int mw = 520, mh = 496;
        int mx = (fb_width() - mw) / 2, my = fb_height() - TASKBAR_H - mh - 8;
        if (start_power_open) {
            int px = mx + mw - 134, py = my + mh - 146;
            if (ui_in(ev.x, ev.y, px, py, 122, 92)) {
                if (ui_in(ev.x, ev.y, px + 8, py + 6, 106, 24)) { close_overlays(); desktop_open_app(AppId::Recovery); return; }
                if (ui_in(ev.x, ev.y, px + 8, py + 34, 106, 24)) os_reboot();
                if (ui_in(ev.x, ev.y, px + 8, py + 62, 106, 24)) os_poweroff();
                return;
            }
        }
        if (ui_in(ev.x, ev.y, mx, my, mw, mh)) {
            if (ui_in(ev.x, ev.y, mx + mw - 110, my + 50, 88, 22)) { start_all_apps = !start_all_apps; return; }
            if (ui_in(ev.x, ev.y, mx + mw - 230, my + mh - 38, 62, 26)) { close_overlays(); auth_lock(); serial_line("desktop: locked\n"); return; }
            if (ui_in(ev.x, ev.y, mx + mw - 162, my + mh - 38, 68, 26)) { close_overlays(); auth_logout(); return; }
            if (ui_in(ev.x, ev.y, mx + mw - 88,  my + mh - 38, 70, 26)) { start_power_open = !start_power_open; return; }
            int hits[NUM_APPS];
            int nhits = collect_start_apps(hits, NUM_APPS);
            if (start_all_apps) {
                for (int i = 0; i < nhits && i < 14; i++) {
                    int bx = mx + 22 + (i % 2) * 240, by = my + 82 + (i / 2) * 48;
                    if (ui_in(ev.x, ev.y, bx, by, 232, 42)) { close_overlays(); desktop_open_app(static_cast<AppId>(hits[i])); return; }
                }
            } else {
                for (int i = 0; i < nhits && i < 12; i++) {
                    int bx = mx + 14 + (i % 6) * 82, by = my + 82 + (i / 6) * 68;
                    if (ui_in(ev.x, ev.y, bx, by, 80, 62)) { close_overlays(); desktop_open_app(static_cast<AppId>(hits[i])); return; }
                }
                const File* rf[6];
                int nr = collect_start_recent(rf, 6);
                for (int i = 0; i < nr; i++) {
                    int rx = mx + 22 + (i % 2) * 242, ry = my + 250 + (i / 2) * 42;
                    if (ui_in(ev.x, ev.y, rx, ry, 234, 36)) {
                        close_overlays();
                        if (rf[i]->is_dir) desktop_open_mypc_dir(rf[i]->name);
                        else desktop_open_editor_file(rf[i]->name);
                        return;
                    }
                }
            }
            return;
        }
    }

    // Global Search
    if (search_open && left) {
        int sw = 440, sh = 340, sx = 240, sy = fb_height() - TASKBAR_H - sh - 8;
        if (ui_in(ev.x, ev.y, sx, sy, sw, sh)) {
            SearchHit hits[10];
            int n = collect_search_hits(hits, 10);
            for (int i = 0; i < n; i++) {
                if (ui_in(ev.x, ev.y, sx + 12, sy + 70 + i * 26, sw - 24, 22)) {
                    close_overlays();
                    if (hits[i].kind == 0) desktop_open_app(static_cast<AppId>(hits[i].id));
                    else if (hits[i].kind == 1) {
                        const File* f = fs_slot(hits[i].id);
                        if (f && f->is_dir) desktop_open_mypc_dir(f->name);
                        else if (f) desktop_open_editor_file(f->name);
                    } else if (hits[i].kind == 2) desktop_open_settings_tab(hits[i].id);
                    else {
                        int g = hits[i].id >> 8, c = hits[i].id & 0xFF, gc = 0;
                        const CommandGroup* const* grps = shell_groups(&gc);
                        if (g < gc && c < grps[g]->count) desktop_terminal_run(grps[g]->commands[c].name);
                    }
                    return;
                }
            }
            return;
        }
    }

    // Notifications
    if (notif_open && left) {
        int nw = 300, nh = 280, nx = fb_width() - nw - 8, ny = fb_height() - TASKBAR_H - nh - 6;
        if (ui_in(ev.x, ev.y, nx, ny, nw, nh)) {
            if (ui_in(ev.x, ev.y, nx + nw - 84, ny + 8, 74, 22)) {
                for (Notification& n : notifs) n.used = false;
                unread_notifs = 0;
            }
            return;
        }
    }

    // Taskbar
    int w = fb_width(), h = fb_height(), ty = h - TASKBAR_H;
    if (ev.y >= ty && left) {
        bool was_start = start_open, was_search = search_open, was_notif = notif_open, was_cal = calendar_open;
        close_overlays();
        if (ui_in(ev.x, ev.y, 8, ty + 7, 152, 34)) { desktop_open_app(AppId::Diagnostics); return; }
        if (ui_in(ev.x, ev.y, DOCK_X, ty + 8, 36, 32)) { start_open = !was_start; if (start_open) start_query[0] = '\0'; return; }
        if (ui_in(ev.x, ev.y, 282, ty + 8, 128, 32)) { search_open = !was_search; return; }
        if (ui_in(ev.x, ev.y, 416, ty + 8, 66, 32)) { desktop_open_app(AppId::Assistant); return; }
        int px = PINNED_X;
        for (int p = 0; p < 5; p++) {
            if (ui_in(ev.x, ev.y, px, ty + 8, 34, 32)) { toggle_or_open_app(PINNED_APPS[p]); return; }
            px += 38;
        }
        int rx = EXTRA_X;
        for (int i = 0; i < MAX_WINDOWS && rx + 34 <= EXTRA_END; i++) {
            if (!on_desk(windows[i]) || is_pinned_app(windows[i].app)) continue;
            if (ui_in(ev.x, ev.y, rx, ty + 8, 34, 32)) {
                if (i == top_window_index() && !windows[i].minimized) windows[i].minimized = true;
                else focus_window(i);
                return;
            }
            rx += 38;
        }
        if (ui_in(ev.x, ev.y, w - 254, ty + 8, 60, 32)) { switch_desk(cur_desk + 1); return; }
        if (ui_in(ev.x, ev.y, w - 190, ty + 8, 24, 32)) { desktop_open_settings_tab(4); return; }
        if (ui_in(ev.x, ev.y, w - 162, ty + 8, 24, 32)) { audio_set_muted(!audio_is_muted()); return; }
        if (ui_in(ev.x, ev.y, w - 134, ty + 8, 24, 32)) {
            char sp[FS_MAX_NAME + 1];
            if (desktop_take_screenshot(sp, sizeof(sp))) desktop_open_image_file(sp);
            return;
        }
        if (ui_in(ev.x, ev.y, w - 106, ty + 8, 30, 32)) { notif_open = !was_notif; unread_notifs = 0; return; }
        if (ui_in(ev.x, ev.y, w - 72,  ty + 6, 64, 36)) { calendar_open = !was_cal; return; }
        if (ev.x >= w - 6) {
            bool any_vis = false;
            for (int i = 0; i < MAX_WINDOWS; i++) if (visible(windows[i])) any_vis = true;
            for (int i = 0; i < MAX_WINDOWS; i++) if (on_desk(windows[i])) windows[i].minimized = any_vis;
            return;
        }
        return;
    }

    close_overlays();

    // Windows (topmost first)
    int best = -1, best_z = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        const Window& win = windows[i];
        if (visible(win) && ui_in(ev.x, ev.y, win.x, win.y, win.w, win.h) && win.z_order > best_z) {
            best_z = win.z_order;
            best = i;
        }
    }
    if (best >= 0) {
        focus_window(best);
        Window& win = windows[best];
        if (left && ui_in(ev.x, ev.y, win.x, win.y, win.w, TITLE_H)) {
            if (ui_in(ev.x, ev.y, win.x + win.w - 84, win.y + 4, 24, 20)) { win.minimized = true; return; }
            if (ui_in(ev.x, ev.y, win.x + win.w - 56, win.y + 4, 24, 20)) { toggle_maximize(win); return; }
            if (ui_in(ev.x, ev.y, win.x + win.w - 28, win.y + 4, 24, 20)) { win.used = false; return; }
            if (win.snapped) {
                int fx = ev.x - win.saved_w / 2;
                restore_geometry(win);
                win.x = fx < 0 ? 0 : fx;
                win.y = 0;
            }
            drag_win = best;
            win_off_x = ev.x - win.x;
            win_off_y = ev.y - win.y;
            return;
        }
        if (left && !win.maximized && ui_in(ev.x, ev.y, win.x + win.w - 16, win.y + win.h - 16, 16, 16)) {
            resize_win = best;
            res_start_x = ev.x; res_start_y = ev.y;
            res_base_w = win.w; res_base_h = win.h;
            return;
        }
        drag_src = best; drag_sx = ev.x; drag_sy = ev.y;
        app_click(win, ev.x - (win.x + 1), ev.y - (win.y + TITLE_H + 1), win.w - 2, win.h - TITLE_H - 2, right);
        return;
    }

    // Desktop icons
    for (int i = NUM_APPS - 1; i >= 0; i--) {
        if (ui_in(ev.x, ev.y, icons[i].x - 4, icons[i].y - 4, 82, 74)) {
            if (left) {
                uint32_t now = timer_ticks();
                if (selected_icon == i && now - last_icon_click < 55) {
                    desktop_open_app(icons[i].app);
                    last_icon_click = 0;
                } else {
                    selected_icon = i;
                    last_icon_click = now;
                    drag_icon = i;
                    drag_off_x = ev.x - icons[i].x;
                    drag_off_y = ev.y - icons[i].y;
                }
            }
            return;
        }
    }
    selected_icon = -1;
    if (right) { ctx_open = true; ctx_x = ev.x; ctx_y = ev.y; }
}

void run_shortcut(int i) {
    int top = top_window_index();
    switch (i) {
        case 0: { bool was = start_open; close_overlays(); start_open = !was; break; }
        case 1: { bool was = search_open; close_overlays(); search_open = !was; break; }
        case 2: cycle_windows(); break;
        case 3: case 4: if (top >= 0) snap(windows[top], i == 4); break;
        case 5: if (top >= 0) toggle_maximize(windows[top]); break;
        case 6: if (top >= 0) windows[top].minimized = true; break;
        case 7: if (top >= 0) windows[top].used = false; break;
        case 8: switch_desk(cur_desk + 1); break;
        case 9: switch_desk(cur_desk - 1); break;
        case 10: auth_lock(); serial_line("desktop: locked\n"); break;
        case 11: desktop_open_app(AppId::Terminal); break;
        case 12: desktop_open_app(AppId::Assistant); break;
        case 13: desktop_open_app(AppId::Diagnostics); break;
        case 14: { char sp[FS_MAX_NAME + 1]; if (desktop_take_screenshot(sp, sizeof(sp))) desktop_open_image_file(sp); break; }
        default: clip_open = !clip_open; break;
    }
}

void handle_key(int key) {
    if (!auth_is_logged_in() || auth_is_locked()) {
        if (!auth_is_logged_in() && recovery_standalone) {
            if (key == 27) recovery_standalone = false;
            return;
        }
        bool is_lock = auth_is_locked();
        if (key == '\n') submit_auth(is_lock);
        else ui_type_char(login_pass, sizeof(login_pass), key);
        return;
    }
    if (capture_idx >= 0) {  // rebinding from Settings > Keyboard
        if (key == 27) { capture_idx = -1; return; }
        // A plain printable key would fire while typing, so a shortcut needs a modifier or a special key.
        if ((key & KEY_MODS) || key >= KEY_UP) { shortcuts[capture_idx].key = key; capture_idx = -1; }
        return;
    }
    for (int i = 0; i < NUM_SHORTCUTS; i++) {
        if (shortcuts[i].key == key) { run_shortcut(i); return; }
    }
    if (start_open) {
        if (key == 27) { close_overlays(); return; }
        if (key == '\n') {
            int hits[NUM_APPS];
            if (collect_start_apps(hits, NUM_APPS) > 0) {
                close_overlays();
                desktop_open_app(static_cast<AppId>(hits[0]));
            }
            return;
        }
        ui_type_char(start_query, sizeof(start_query), key);
        return;
    }
    if (search_open) {
        if (key == 27) { search_open = false; return; }
        if (key == '\n') {
            SearchHit hits[1];
            if (collect_search_hits(hits, 1) > 0) {
                close_overlays();
                if (hits[0].kind == 0) desktop_open_app(static_cast<AppId>(hits[0].id));
                else if (hits[0].kind == 2) desktop_open_settings_tab(hits[0].id);
                else if (hits[0].kind == 1) desktop_open_editor_file(fs_slot(hits[0].id)->name);
            }
            return;
        }
        ui_type_char(search_query, sizeof(search_query), key);
        return;
    }
    if (clip_open && key == 27) { clip_open = false; return; }
    if (key == 27) { close_overlays(); return; }
    int top = top_window_index();
    if (top >= 0) {
        app_key(windows[top], key);
    } else if (key == '\n' && selected_icon >= 0) {
        desktop_open_app(icons[selected_icon].app);
    }
}
}  // namespace

void desktop_notify(const char* title, const char* body) {
    for (int i = 5; i > 0; i--) notifs[i] = notifs[i - 1];
    notifs[0].used = true;
    shell_copy(notifs[0].title, sizeof(notifs[0].title), title);
    shell_copy(notifs[0].body, sizeof(notifs[0].body), body);
    DateTime dt = rtc_now();
    notifs[0].hour = dt.hour;
    notifs[0].minute = dt.minute;
    unread_notifs++;
}

void desktop_open_app(AppId app) {
    int id = static_cast<int>(app);
    push_recent(app);
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (windows[i].used && windows[i].app == app) {
            cur_desk = windows[i].desk;
            focus_window(i);
            return;
        }
    }
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (!windows[i].used) {
            windows[i] = {};
            windows[i].used = true;
            windows[i].desk = cur_desk;
            windows[i].app = app;
            windows[i].title = APP_META[id].name;
            windows[i].w = APP_META[id].def_w;
            windows[i].h = APP_META[id].def_h;
            windows[i].x = 140 + (i % 5) * 32;
            windows[i].y = 32 + (i % 5) * 26;
            focus_window(i);
            return;
        }
    }
}

void desktop_open_settings_tab(int tab) {
    sys_settings_select(tab);
    desktop_open_app(AppId::Settings);
}

void desktop_request_exit_to_cli() { exit_to_cli = true; }

int desktop_shortcut_count() { return NUM_SHORTCUTS; }
const char* desktop_shortcut_name(int i) { return i >= 0 && i < NUM_SHORTCUTS ? shortcuts[i].name : ""; }
int desktop_shortcut_key(int i) { return i >= 0 && i < NUM_SHORTCUTS ? shortcuts[i].key : 0; }
void desktop_shortcut_capture(int i) { capture_idx = (i >= 0 && i < NUM_SHORTCUTS) ? i : -1; }
int desktop_shortcut_capturing() { return capture_idx; }

void desktop_key_name(int key, char* out, int cap) {
    int p = 0;
    out[0] = '\0';
    if (key & KEY_CTRL) ui_fmt_s(out, p, cap, "Ctrl+");
    if (key & KEY_ALT) ui_fmt_s(out, p, cap, "Alt+");
    int k = key & ~KEY_MODS;
    static const struct { int key; const char* name; } NAMES[] = {
        {KEY_UP, "Up"}, {KEY_DOWN, "Down"}, {KEY_LEFT, "Left"}, {KEY_RIGHT, "Right"}, {KEY_HOME, "Home"},
        {KEY_END, "End"}, {KEY_DELETE, "Del"}, {KEY_SUPER, "Super"}, {' ', "Space"}, {'\t', "Tab"}, {'\n', "Enter"}};
    for (const auto& n : NAMES) if (n.key == k) { ui_fmt_s(out, p, cap, n.name); return; }
    if (k >= 'a' && k <= 'z') { char c[2] = {static_cast<char>(k - 32), 0}; ui_fmt_s(out, p, cap, c); return; }
    if (k > ' ' && k < 0x7F) { char c[2] = {static_cast<char>(k), 0}; ui_fmt_s(out, p, cap, c); return; }
    ui_fmt_u(out, p, cap, static_cast<uint32_t>(k));
}

AppId desktop_app_from_key(const char* key) {
    for (int i = 0; i < static_cast<int>(AppId::Count); i++) {
        if (strcmp(key, APP_KEYS[i]) == 0) return static_cast<AppId>(i);
    }
    return AppId::Count;
}

const char* desktop_app_key(AppId app) {
    int i = static_cast<int>(app);
    return i >= 0 && i < static_cast<int>(AppId::Count) ? APP_KEYS[i] : "";
}

bool desktop_winop_from_name(const char* name, WinOp* out) {
    static const struct { const char* name; WinOp op; } OPS[] = {
        {"close", WinOp::Close}, {"minimize", WinOp::Minimize}, {"maximize", WinOp::Maximize},
        {"restore", WinOp::Restore}, {"focus", WinOp::Front}, {"left", WinOp::SnapLeft},
        {"right", WinOp::SnapRight}};
    for (const auto& o : OPS) {
        if (strcmp(name, o.name) == 0) { *out = o.op; return true; }
    }
    return false;
}

bool desktop_window_op(AppId app, WinOp op) {
    int idx = -1;
    if (app == AppId::Count) idx = top_window_index();  // "this window"
    for (int i = 0; i < MAX_WINDOWS && idx < 0; i++) {
        if (windows[i].used && windows[i].app == app) idx = i;
    }
    if (idx < 0) return false;
    Window& w = windows[idx];
    if (op != WinOp::Close && op != WinOp::Minimize) { cur_desk = w.desk; focus_window(idx); }
    switch (op) {
        case WinOp::Close: w.used = false; break;
        case WinOp::Minimize: w.minimized = true; break;
        case WinOp::Maximize: if (!w.maximized) toggle_maximize(w); break;
        case WinOp::Restore: if (w.maximized || w.snapped) restore_geometry(w); break;
        case WinOp::Front: break;
        case WinOp::SnapLeft: snap(w, false); break;
        case WinOp::SnapRight: snap(w, true); break;
    }
    return true;
}

int desktop_describe_windows(char* out, int cap) {
    int p = 0, top = top_window_index();
    out[0] = '\0';
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (!windows[i].used) continue;
        if (p) ui_fmt_s(out, p, cap, ",");
        ui_fmt_s(out, p, cap, APP_KEYS[static_cast<int>(windows[i].app)]);
        if (i == top) ui_fmt_s(out, p, cap, "*");
        if (windows[i].minimized) ui_fmt_s(out, p, cap, "-");
        if (windows[i].desk != cur_desk) { ui_fmt_s(out, p, cap, "@"); ui_fmt_u(out, p, cap, static_cast<uint32_t>(windows[i].desk + 1)); }
    }
    return p;
}

bool desktop_open_app_tab(AppId app, const char* tab) {
    bool ok = app == AppId::Diagnostics ? diag_set_tab(tab) : sys_app_set_tab(app, tab);
    if (ok) desktop_open_app(app);
    return ok;
}

const char* desktop_app_tab(AppId app) {
    return app == AppId::Diagnostics ? diag_tab() : sys_app_tab(app);
}

int desktop_current_desk() { return cur_desk + 1; }
void desktop_set_desk(int desk) { switch_desk(desk - 1); }

void desktop_offer_drag(const char* path) {
    shell_copy(drag_path, sizeof(drag_path), path);
    drag_active = false;
}

AppId desktop_focused_app() {
    int top = top_window_index();
    return top >= 0 ? windows[top].app : AppId::Count;
}
uint32_t desktop_autolock_minutes() { return autolock_minutes; }
void desktop_set_autolock_minutes(uint32_t minutes) {
    autolock_minutes = minutes;
    last_input_tick = timer_ticks();
    audit_log("AUTOLOCK_SET", minutes ? "enabled" : "disabled");
}

bool desktop_take_screenshot(char* out_path, int cap) {
    render_scene();
    uint32_t sw = static_cast<uint32_t>(fb_width()), sh = static_cast<uint32_t>(fb_height());
    uint32_t* src = fb_backbuffer();
    if (!src || sw == 0 || sh == 0) return false;

    const uint32_t bw = 160, bh = 120, stride = bw * 3;
    static uint8_t bmp[54 + bw * bh * 3];
    memset(bmp, 0, sizeof(bmp));
    bmp[0] = 'B'; bmp[1] = 'M';
    uint32_t fsz = sizeof(bmp);
    memcpy(bmp + 2, &fsz, 4);
    bmp[10] = 54; bmp[14] = 40;
    memcpy(bmp + 18, &bw, 4);
    memcpy(bmp + 22, &bh, 4);
    bmp[26] = 1; bmp[28] = 24;

    for (uint32_t y = 0; y < bh; y++) {
        uint32_t sy = (y * sh) / bh;
        for (uint32_t x = 0; x < bw; x++) {
            uint32_t sx = (x * sw) / bw;
            uint32_t pix = src[sy * sw + sx];
            uint8_t* dst = bmp + 54 + (bh - 1 - y) * stride + x * 3;
            dst[0] = static_cast<uint8_t>(pix);
            dst[1] = static_cast<uint8_t>(pix >> 8);
            dst[2] = static_cast<uint8_t>(pix >> 16);
        }
    }

    fs_mkdir("shots");
    char path[FS_MAX_NAME + 1]; int p = 0;
    ui_fmt_s(path, p, sizeof(path), "shots/shot_");
    ui_fmt_u(path, p, sizeof(path), shot_seq++);
    ui_fmt_s(path, p, sizeof(path), ".bmp");
    if (fs_write(path, reinterpret_cast<const char*>(bmp), sizeof(bmp)) != FsStatus::Ok) {
        return false;
    }
    if (out_path && cap > 0) shell_copy(out_path, cap, path);
    desktop_notify("Screenshot Saved", path);
    serial_line("desktop: screenshot ok\n");
    return true;
}

void desktop_run() {
    if (!fb_active() && !fb_init(1024, 768)) {
        kprintf("Graphics framebuffer unavailable; staying in CLI.\n");
        return;
    }
    mouse_init(fb_width(), fb_height());
    init_icons();
    apps_init_state();
    memset(windows, 0, sizeof(windows));
    exit_to_cli = false;
    recovery_standalone = false;
    close_overlays();
    desktop_notify("TriOS Desktop", "Welcome! Sign in to begin.");

    last_input_tick = timer_ticks();
    render_all();
    fb_present();
    serial_line("desktop: fb ready\n");

    uint32_t last_refresh = timer_ticks(), last_full = timer_ticks();
    bool hover_due = false;
    for (;;) {
        if (exit_to_cli) {
            fb_shutdown();
            vga_init();
            return;
        }
        net_poll();
        uint32_t alex_rev = alex_revision();
        alex_tick();
        diag_sample();
        clip_tick();
        bool dirty = alex_rev != alex_revision();  // Alex changes show at once, not at the next refresh
        MouseEvent mev;
        bool moved = false;
        while (mouse_poll(&mev)) {
            handle_mouse(mev);
            // Buttons mean clicks or drags: full frame. A plain move only needs the cursor now;
            // hover highlights follow with a full frame at most 150 ms later.
            if (mev.buttons || mev.pressed || mev.released) dirty = true;
            else moved = true;
            last_input_tick = timer_ticks();
        }
        int key;
        while ((key = keyboard_poll()) != 0) {
            handle_key(key);
            dirty = true;
            last_input_tick = timer_ticks();
        }
        // Session expiry: an unattended signed-in desktop locks itself.
        if (autolock_minutes && auth_is_logged_in() && !auth_is_locked() &&
            timer_ticks() - last_input_tick > autolock_minutes * 60 * 100) {
            auth_lock();
            audit_log("SESSION_EXPIRED", "idle timeout");
            serial_line("desktop: locked\n");
            dirty = true;
        }
        // A full frame costs ~150 ms of host time under QEMU, so redrawing an unchanged screen 4x a
        // second kept the idle desktop ~50% busy. Input and Alex redraw at once; the clock shows
        // minutes and Diagnostics samples every 1 s at most, so a 1 s refresh loses nothing.
        if (timer_ticks() - last_refresh >= 100) {
            last_refresh = timer_ticks();
            dirty = true;
        }
        if (moved && !dirty) {
            MouseState ms = mouse_state();
            move_cursor_only(ms.x, ms.y);
            hover_due = true;
        }
        if (hover_due && timer_ticks() - last_full >= 15) dirty = true;
        if (dirty) {
            render_all();
            fb_present();
            last_full = timer_ticks();
            hover_due = false;
        }
        kstat_idle_wait(cpu_wait);
    }
}
