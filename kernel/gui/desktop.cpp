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
#include "ports.h"
#include "ramfs.h"
#include "rtc.h"
#include "serial.h"
#include "shell.h"
#include "timer.h"
#include "ui.h"
#include "vga.h"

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
bool search_open = false;
bool notif_open = false;
bool calendar_open = false;
bool ctx_open = false;
int ctx_x = 0, ctx_y = 0;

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
constexpr int START_ROW = 34, START_TILE_H = 30;  // 7 launcher rows fit above "Recent:" (y+328)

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
    start_open = search_open = notif_open = calendar_open = ctx_open = clip_open = false;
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

constexpr int PINNED_X = 256;  // after Start, Search and the Alex pill
constexpr int PILLS_END = 1024 - 322;  // running-app pills stop before the desktop switcher
constexpr int PILL_W = 80;
constexpr AppId PINNED_APPS[5] = {
    AppId::MyPC, AppId::Terminal, AppId::Browser, AppId::Settings, AppId::ImageViewer
};

void draw_taskbar() {
    const Theme& t = gfx_theme();
    int w = fb_width(), h = fb_height(), ty = h - TASKBAR_H;
    gfx_fill_rect(0, ty, w, TASKBAR_H, t.taskbar);
    gfx_fill_rect(0, ty, w, 1, t.taskbar_border);

    ui_btn(8, ty + 7, 82, 30, "  Start", start_open);
    gfx_draw_icon(14, ty + 14, 16, IconId::AppMgr);
    ui_btn(96, ty + 7, 72, 30, "Search", search_open);

    // Alex pill: status strip is muted (bridge off), accent (ready) or success (working)
    const char* badge = alex_badge();
    ui_btn(176, ty + 7, 72, 30, "    Alex");
    gfx_draw_icon(184, ty + 14, 16, IconId::Assistant);
    gfx_fill_rect(188, ty + 34, 48, 2, badge[5] == 'O' ? t.text_muted : badge[5] == 'R' ? t.accent : t.success);

    // Pinned quick-launch icons
    int x = PINNED_X;
    for (int p = 0; p < 5; p++) {
        bool hov = ui_in(ui_cursor_x, ui_cursor_y, x, ty + 7, 32, 30);
        gfx_round_rect(x, ty + 7, 32, 30, 3, hov ? t.surface_hover : t.surface_alt,
                       hov ? t.border_focus : t.border);
        gfx_draw_icon(x + 6, ty + 12, 20, APP_META[static_cast<int>(PINNED_APPS[p])].icon);
        x += 36;
    }

    // Running windows with Windows 11-style active underline
    x += 6;
    int top = top_window_index();
    for (int i = 0; i < MAX_WINDOWS && x <= PILLS_END - PILL_W; i++) {
        if (!on_desk(windows[i])) continue;
        bool is_top = (i == top && !windows[i].minimized);
        ui_btn(x, ty + 7, PILL_W, 30, windows[i].title, false, false, is_top);
        gfx_fill_rect(x + 12, ty + 34, is_top ? PILL_W - 24 : 16, is_top ? 3 : 2,
                      is_top ? t.accent : t.text_muted);
        x += PILL_W + 4;
    }

    // Virtual desktop switcher: click cycles 1..4 (Ctrl+Alt+Left/Right also switch)
    char dk[8]; int dp = 0;
    ui_fmt_s(dk, dp, 8, "Desk "); ui_fmt_u(dk, dp, 8, static_cast<uint32_t>(cur_desk + 1));
    ui_btn(w - 316, ty + 7, 60, 30, dk);

    // System tray: Net, Audio, Screenshot, Notifications, RTC Clock
    int tx = w - 252;
    gfx_round_rect(tx, ty + 7, 28, 30, 3, t.surface_alt, net_stats().nic_ready ? t.border_focus : t.border);
    gfx_draw_icon(tx + 5, ty + 13, 18, IconId::Net);

    gfx_round_rect(tx + 32, ty + 7, 28, 30, 3, t.surface_alt, audio_is_muted() ? t.danger : t.border);
    gfx_draw_icon(tx + 37, ty + 13, 18, IconId::Audio);

    bool sh_hov = ui_in(ui_cursor_x, ui_cursor_y, tx + 64, ty + 7, 28, 30);
    gfx_round_rect(tx + 64, ty + 7, 28, 30, 3, sh_hov ? t.surface_hover : t.surface_alt,
                   sh_hov ? t.border_focus : t.border);
    gfx_draw_icon(tx + 69, ty + 13, 18, IconId::Screenshot);

    gfx_round_rect(tx + 96, ty + 7, 36, 30, 3, t.surface_alt, notif_open ? t.border_focus : t.border);
    gfx_draw_icon(tx + 101, ty + 13, 18, IconId::Bell);
    if (unread_notifs > 0) {
        char nb[4]; int np = 0; ui_fmt_u(nb, np, 4, static_cast<uint32_t>(unread_notifs));
        gfx_draw_text(tx + 120, ty + 13, nb, t.accent);
    }

    DateTime dt = rtc_now();
    char clk[16]; int cp = 0;
    if (dt.hour < 10) ui_fmt_s(clk, cp, 16, "0"); ui_fmt_u(clk, cp, 16, dt.hour); ui_fmt_s(clk, cp, 16, ":");
    if (dt.minute < 10) ui_fmt_s(clk, cp, 16, "0"); ui_fmt_u(clk, cp, 16, dt.minute);
    ui_btn(w - 114, ty + 7, 106, 30, clk, calendar_open);
}

void draw_start_menu() {
    if (!start_open) return;
    const Theme& t = gfx_theme();
    int mw = 390, mh = 468, mx = 8, my = fb_height() - TASKBAR_H - mh - 6;
    gfx_shadow_rect(mx, my, mw, mh);
    gfx_round_rect(mx, my, mw, mh, 6, t.surface, t.border);

    // User header
    gfx_fill_rect(mx + 1, my + 1, mw - 2, 48, t.surface_alt);
    gfx_draw_icon(mx + 12, my + 12, 24, IconId::User);
    gfx_draw_text(mx + 44, my + 10, auth_username(), t.text);
    gfx_draw_text(mx + 44, my + 28, auth_is_admin() ? "Administrator" : "Standard User", t.text_muted);
    ui_btn(mx + mw - 144, my + 11, 64, 26, "Lock");
    ui_btn(mx + mw - 74, my + 11, 64, 26, "Logout");

    gfx_draw_text(mx + 14, my + 58, "Applications", t.text_muted);
    for (int i = 0; i < NUM_APPS; i++) {
        int col = i % 2, row = i / 2;
        int bx = mx + 12 + col * 184, by = my + 80 + row * START_ROW;
        bool hov = ui_in(ui_cursor_x, ui_cursor_y, bx, by, 178, START_TILE_H);
        gfx_round_rect(bx, by, 178, START_TILE_H, 4, hov ? t.surface_hover : t.surface_alt,
                       hov ? t.border_focus : t.border);
        gfx_draw_icon(bx + 8, by + 5, 20, APP_META[i].icon);
        gfx_draw_text(bx + 34, by + 7, APP_META[i].name, t.text);
    }

    gfx_draw_text(mx + 14, my + 328, "Recent:", t.text_muted);
    for (int i = 0; i < 3; i++) {
        ui_btn(mx + 14 + i * 120, my + 348, 114, 24, APP_META[recent_apps[i]].name);
    }

    // Power strip
    gfx_fill_rect(mx + 1, my + mh - 46, mw - 2, 45, t.surface_alt);
    ui_btn(mx + 12, my + mh - 36, 112, 26, "Recovery");
    ui_btn(mx + 136, my + mh - 36, 112, 26, "Restart");
    ui_btn(mx + 260, my + mh - 36, 118, 26, "Power Off", false, true);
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
    int sw = 440, sh = 340, sx = 88, sy = fb_height() - TASKBAR_H - sh - 6;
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
        int mw = 390, mh = 468, mx = 8, my = fb_height() - TASKBAR_H - mh - 6;
        if (ui_in(ev.x, ev.y, mx, my, mw, mh)) {
            if (ui_in(ev.x, ev.y, mx + mw - 144, my + 11, 64, 26)) { close_overlays(); auth_lock(); serial_line("desktop: locked\n"); return; }
            if (ui_in(ev.x, ev.y, mx + mw - 74, my + 11, 64, 26)) { close_overlays(); auth_logout(); return; }
            for (int i = 0; i < NUM_APPS; i++) {
                int bx = mx + 12 + (i % 2) * 184, by = my + 80 + (i / 2) * START_ROW;
                if (ui_in(ev.x, ev.y, bx, by, 178, START_TILE_H)) { close_overlays(); desktop_open_app(static_cast<AppId>(i)); return; }
            }
            for (int i = 0; i < 3; i++) {
                if (ui_in(ev.x, ev.y, mx + 14 + i * 120, my + 348, 114, 24)) {
                    close_overlays(); desktop_open_app(static_cast<AppId>(recent_apps[i])); return;
                }
            }
            if (ui_in(ev.x, ev.y, mx + 12, my + mh - 36, 112, 26)) { close_overlays(); desktop_open_app(AppId::Recovery); return; }
            if (ui_in(ev.x, ev.y, mx + 136, my + mh - 36, 112, 26)) os_reboot();
            if (ui_in(ev.x, ev.y, mx + 260, my + mh - 36, 118, 26)) os_poweroff();
            return;
        }
    }

    // Global Search
    if (search_open && left) {
        int sw = 440, sh = 340, sx = 88, sy = fb_height() - TASKBAR_H - sh - 6;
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
        if (ui_in(ev.x, ev.y, 8, ty + 7, 82, 30)) { start_open = !was_start; return; }
        if (ui_in(ev.x, ev.y, 96, ty + 7, 72, 30)) { search_open = !was_search; return; }
        if (ui_in(ev.x, ev.y, 176, ty + 7, 72, 30)) { desktop_open_app(AppId::Assistant); return; }
        int px = PINNED_X;
        for (int p = 0; p < 5; p++) {
            if (ui_in(ev.x, ev.y, px, ty + 7, 32, 30)) { desktop_open_app(PINNED_APPS[p]); return; }
            px += 36;
        }
        int rx = px + 6;
        for (int i = 0; i < MAX_WINDOWS && rx <= PILLS_END - PILL_W; i++) {
            if (!on_desk(windows[i])) continue;
            if (ui_in(ev.x, ev.y, rx, ty + 7, PILL_W, 30)) {
                if (i == top_window_index() && !windows[i].minimized) windows[i].minimized = true;
                else focus_window(i);
                return;
            }
            rx += PILL_W + 4;
        }
        if (ui_in(ev.x, ev.y, w - 316, ty + 7, 60, 30)) { switch_desk(cur_desk + 1); return; }
        int tx = w - 252;
        if (ui_in(ev.x, ev.y, tx, ty + 7, 28, 30)) { desktop_open_settings_tab(4); return; }
        if (ui_in(ev.x, ev.y, tx + 32, ty + 7, 28, 30)) { audio_set_muted(!audio_is_muted()); return; }
        if (ui_in(ev.x, ev.y, tx + 64, ty + 7, 28, 30)) {
            char sp[FS_MAX_NAME + 1];
            if (desktop_take_screenshot(sp, sizeof(sp))) desktop_open_image_file(sp);
            return;
        }
        if (ui_in(ev.x, ev.y, tx + 96, ty + 7, 36, 30)) { notif_open = !was_notif; unread_notifs = 0; return; }
        if (ui_in(ev.x, ev.y, w - 114, ty + 7, 106, 30)) { calendar_open = !was_cal; return; }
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
    desktop_open_app(AppId::Settings);
    // Pass synthetic click on sidebar tab
    int top = top_window_index();
    if (top >= 0 && windows[top].app == AppId::Settings) {
        app_click(windows[top], 20, 14 + tab * 28, windows[top].w - 2, windows[top].h - TITLE_H - 2, false);
    }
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
