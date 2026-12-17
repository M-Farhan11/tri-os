#include "desktop.h"
#include "asmlib.h"
#include "ata.h"
#include "auth.h"
#include "clipboard.h"
#include "console.h"
#include "elf.h"
#include "keyboard.h"
#include "net.h"
#include "ramfs.h"
#include "shell.h"
#include "ui.h"

// Shared dispatchers defined in apps_sys.cpp
void sys_app_draw(const Window& win, int cx, int cy, int cw, int ch);
void sys_app_click(const Window& win, int rx, int ry, int cw, int ch, bool right_btn);
void sys_app_key(const Window& win, int key);
void sys_apps_init();

namespace {
bool ends_with_ci(const char* s, const char* suf) {
    if (!s || !suf) return false;
    int ls = static_cast<int>(strlen(s)), lf = static_cast<int>(strlen(suf));
    if (ls < lf) return false;
    for (int i = 0; i < lf; i++) {
        char a = s[ls - lf + i], b = suf[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return false;
    }
    return true;
}

// ============================================================================
// 1. MY PC (Windows 11 "This PC" File Explorer: Tabs, Drives, Tree & CRUD)
// ============================================================================
constexpr int MYPC_MAX_TABS = 3;
constexpr int MYPC_HIST_MAX = 8;

struct MyPcLoc {
    bool home;
    char path[FS_MAX_NAME + 1];
};

struct MyPcTab {
    bool used;
    bool home;  // true = "This PC" Drives & Quick Folders view
    char path[FS_MAX_NAME + 1];
    int selected;
    int scroll;
    MyPcLoc hist[MYPC_HIST_MAX];
    int hist_pos;
    int hist_len;
};

struct MyPcState {
    MyPcTab tabs[MYPC_MAX_TABS];
    int active;
    char search[32];
    char new_name[32];
    char clip_src[FS_MAX_NAME + 1];
    bool clip_cut;
    int focus_field;  // 0 = none, 1 = search, 2 = new_name
    bool sort_by_size;
    bool show_props;
    char status[64];
} mypc = {};

struct MyPcNavItem {
    const char* label;
    const char* path;
    IconId icon;
    int8_t kind;  // 0 = dir, 1 = This PC home, 2 = Net status
};

const MyPcNavItem MYPC_NAV[9] = {
    {"Home",          "",       IconId::Folder,   0},
    {"Gallery",       "shots",  IconId::ImageViewer, 0},
    {"docs",          "docs",   IconId::Folder,   0},
    {"apps",          "apps",   IconId::Folder,   0},
    {"shots",         "shots",  IconId::Folder,   0},
    {"system",        "system", IconId::Folder,   0},
    {"This PC",       "",       IconId::MyPC,     1},
    {"Local (C:)",    "",       IconId::MyPC,     0},
    {"Network",       "",       IconId::Net,      2},
};

MyPcTab& mypc_tab() {
    if (!mypc.tabs[mypc.active].used) {
        mypc.tabs[mypc.active] = {};
        mypc.tabs[mypc.active].used = true;
        mypc.tabs[mypc.active].home = true;
        mypc.tabs[mypc.active].selected = -1;
        mypc.tabs[mypc.active].hist[0].home = true;
        mypc.tabs[mypc.active].hist_len = 1;
    }
    return mypc.tabs[mypc.active];
}

void mypc_navigate(bool home, const char* path, bool record = true) {
    MyPcTab& tab = mypc_tab();
    tab.home = home;
    shell_copy(tab.path, sizeof(tab.path), (!home && path) ? path : "");
    tab.selected = -1;
    tab.scroll = 0;
    if (record) {
        if (tab.hist_pos + 1 < MYPC_HIST_MAX) {
            tab.hist_pos++;
        } else {
            for (int i = 0; i < MYPC_HIST_MAX - 1; i++) tab.hist[i] = tab.hist[i + 1];
        }
        tab.hist[tab.hist_pos].home = tab.home;
        shell_copy(tab.hist[tab.hist_pos].path, sizeof(tab.hist[tab.hist_pos].path), tab.path);
        tab.hist_len = tab.hist_pos + 1;
    }
}

struct FsEntryView {
    const File* f;
    char short_name[FS_MAX_NAME + 1];
};

int collect_dir_entries(FsEntryView* out, int cap) {
    const MyPcTab& tab = mypc_tab();
    int n = 0;
    uint32_t plen = strlen(tab.path);
    bool global_search = (mypc.search[0] != '\0' && tab.home);
    for (int i = 0; i < FS_MAX_FILES && n < cap; i++) {
        const File* f = fs_slot(i);
        if (!f) continue;
        const char* disp = nullptr;
        if (global_search) {
            disp = f->name;
        } else if (plen == 0) {
            bool has_slash = false;
            for (const char* p = f->name; *p; p++) if (*p == '/') { has_slash = true; break; }
            if (!has_slash) disp = f->name;
        } else if (memcmp(f->name, tab.path, plen) == 0 && f->name[plen] == '/') {
            const char* rest = f->name + plen + 1;
            bool nested = false;
            for (const char* p = rest; *p; p++) if (*p == '/') { nested = true; break; }
            if (!nested) disp = rest;
        }
        if (!disp || !ui_contains_ci(disp, mypc.search)) continue;
        out[n].f = f;
        shell_copy(out[n].short_name, sizeof(out[n].short_name), disp);
        n++;
    }
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            bool swap = false;
            if (out[i].f->is_dir != out[j].f->is_dir) swap = !out[i].f->is_dir;
            else if (mypc.sort_by_size) swap = out[j].f->size > out[i].f->size;
            else swap = strcmp(out[i].short_name, out[j].short_name) > 0;
            if (swap) { FsEntryView tmp = out[i]; out[i] = out[j]; out[j] = tmp; }
        }
    }
    return n;
}

void mypc_join(const char* name, char* out, int cap) {
    const MyPcTab& tab = mypc_tab();
    int pos = 0;
    if (tab.path[0]) { ui_fmt_s(out, pos, cap, tab.path); ui_fmt_s(out, pos, cap, "/"); }
    ui_fmt_s(out, pos, cap, name);
}

void draw_drive_card(int x, int y, int w, const char* title, uint32_t used_val,
                     uint32_t tot_val, const char* sub, IconId icon) {
    const Theme& t = gfx_theme();
    bool hov = ui_in(ui_cursor_x, ui_cursor_y, x, y, w, 72);
    gfx_round_rect(x, y, w, 72, 4, hov ? t.surface_hover : t.surface_alt, hov ? t.border_focus : t.border);
    gfx_draw_icon(x + 12, y + 14, 32, icon);
    gfx_draw_text(x + 52, y + 10, title, t.text, (w - 60) / FONT_W);
    int pct = tot_val > 0 ? static_cast<int>((used_val * 100u) / tot_val) : 0;
    ui_bar(x + 52, y + 30, w - 64, 12, pct, t.accent);
    gfx_draw_text(x + 52, y + 48, sub, t.text_muted, (w - 60) / FONT_W);
}

void draw_mypc(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    const MyPcTab& tab = mypc_tab();

    // 1. Tab Strip
    gfx_fill_rect(cx, cy, cw, 28, t.title_active);
    int tx = cx + 6;
    for (int i = 0; i < MYPC_MAX_TABS; i++) {
        if (!mypc.tabs[i].used) continue;
        bool act = (i == mypc.active);
        const char* lbl = mypc.tabs[i].home ? "This PC"
                          : (mypc.tabs[i].path[0] ? mypc.tabs[i].path : "Local (C:)");
        gfx_round_rect(tx, cy + 3, 128, 25, 3, act ? t.surface : t.surface_alt, act ? t.border : 0);
        gfx_draw_icon(tx + 6, cy + 8, 16, mypc.tabs[i].home ? IconId::MyPC : IconId::Folder);
        gfx_draw_text(tx + 26, cy + 8, lbl, act ? t.text : t.text_muted, 10);
        gfx_draw_text(tx + 112, cy + 8, "x", t.text_muted);
        tx += 132;
    }
    if (tx + 26 < cx + cw) ui_btn(tx, cy + 4, 24, 22, "+");

    // 2. Navigation + Breadcrumb + Search bar
    int ny = cy + 30;
    gfx_fill_rect(cx, ny, cw, 30, t.surface_alt);
    ui_btn(cx + 6,  ny + 3, 24, 24, "<");
    ui_btn(cx + 32, ny + 3, 24, 24, ">");
    ui_btn(cx + 58, ny + 3, 24, 24, "^");
    ui_btn(cx + 84, ny + 3, 24, 24, "R");

    int bcx = cx + 114, bcw = cw - 282;
    gfx_round_rect(bcx, ny + 3, bcw, 24, 3, t.surface, t.border);
    gfx_draw_icon(bcx + 6, ny + 7, 16, IconId::MyPC);
    char crumb[80]; int cp = 0;
    ui_fmt_s(crumb, cp, 80, "> This PC");
    if (!tab.home) {
        ui_fmt_s(crumb, cp, 80, " > Local (C:)");
        if (tab.path[0]) { ui_fmt_s(crumb, cp, 80, " > "); ui_fmt_s(crumb, cp, 80, tab.path); }
    }
    gfx_draw_text(bcx + 26, ny + 7, crumb, t.text, (bcw - 32) / FONT_W);
    ui_box(cx + cw - 162, ny + 3, 154, 24, mypc.search, mypc.focus_field == 1, false, "Search This PC");

    // 3. Command Ribbon
    int ry = cy + 62;
    gfx_fill_rect(cx, ry, cw, 32, t.surface);
    gfx_fill_rect(cx, ry + 31, cw, 1, t.border);
    ui_box(cx + 8, ry + 4, 96, 24, mypc.new_name, mypc.focus_field == 2, false, "Name...");
    ui_btn(cx + 108, ry + 4, 52, 24, "+File", mypc.new_name[0] != '\0');
    ui_btn(cx + 164, ry + 4, 46, 24, "+Dir");
    ui_btn(cx + 214, ry + 4, 44, 24, "Copy");
    ui_btn(cx + 262, ry + 4, 38, 24, "Cut");
    ui_btn(cx + 304, ry + 4, 50, 24, "Paste");
    ui_btn(cx + 358, ry + 4, 38, 24, "Ren");
    ui_btn(cx + 400, ry + 4, 38, 24, "Del", false, true);
    ui_btn(cx + 442, ry + 4, 48, 24, mypc.sort_by_size ? "Size" : "Name");
    ui_btn(cx + cw - 78, ry + 4, 70, 24, "Details", false, false, mypc.show_props);

    // 4. Left Navigation Tree
    int by = cy + 96, bh = ch - 122;
    int side_w = 148;
    gfx_fill_rect(cx, by, side_w, bh, t.surface);
    gfx_fill_rect(cx + side_w, by, 1, bh, t.border);
    for (int i = 0; i < 9; i++) {
        int iy = by + 6 + i * 26 + (i >= 2 ? 4 : 0) + (i >= 6 ? 6 : 0);
        if (i == 2 || i == 6) gfx_fill_rect(cx + 10, iy - 4, side_w - 20, 1, t.border);
        if (iy + 24 > by + bh) break;
        bool act = false;
        if (MYPC_NAV[i].kind == 1) act = tab.home;
        else if (MYPC_NAV[i].kind == 0) act = !tab.home && strcmp(tab.path, MYPC_NAV[i].path) == 0;
        ui_nav_item(cx + 4, iy, side_w - 8, 24, MYPC_NAV[i].icon, MYPC_NAV[i].label, act);
    }

    // 5. Main Pane (Drives overview OR Directory list)
    int px = cx + side_w + 10, pw = cw - side_w - 18;
    FsEntryView list[FS_MAX_FILES];
    int count = collect_dir_entries(list, FS_MAX_FILES);

    if (tab.home && mypc.search[0] == '\0') {
        gfx_draw_text(px, by + 8, "Devices and drives (2)", t.text);
        uint32_t used_s = fs_disk_used_sectors(), tot_s = fs_disk_total_sectors();
        uint32_t free_kb = (tot_s > used_s ? tot_s - used_s : 0) / 2;
        uint32_t tot_kb = tot_s / 2;
        char csub[40]; int sp = 0;
        ui_fmt_u(csub, sp, 40, free_kb); ui_fmt_s(csub, sp, 40, " KB free of ");
        ui_fmt_u(csub, sp, 40, tot_kb); ui_fmt_s(csub, sp, 40, " KB");
        draw_drive_card(px, by + 30, 244, ata_ready() ? "Local Disk (C:)" : "Disk Image (C:)",
                        used_s, tot_s, csub, IconId::MyPC);

        uint32_t used_slots = 0;
        for (int i = 0; i < FS_MAX_FILES; i++) if (fs_slot(i)) used_slots++;
        char rsub[40]; int rp = 0;
        ui_fmt_u(rsub, rp, 40, FS_MAX_FILES - used_slots); ui_fmt_s(rsub, rp, 40, " free of ");
        ui_fmt_u(rsub, rp, 40, FS_MAX_FILES); ui_fmt_s(rsub, rp, 40, " slots");
        draw_drive_card(px + 256, by + 30, 244, "RAM Table (R:)", used_slots, FS_MAX_FILES, rsub, IconId::TaskMgr);

        gfx_draw_text(px, by + 118, "Pinned folders", t.text);
        const char* const pdirs[4] = {"docs", "apps", "shots", "system"};
        for (int i = 0; i < 4; i++) {
            int fx = px + i * 124, fy = by + 140;
            bool hov = ui_in(ui_cursor_x, ui_cursor_y, fx, fy, 116, 48);
            gfx_round_rect(fx, fy, 116, 48, 4, hov ? t.surface_hover : t.surface_alt, hov ? t.border_focus : t.border);
            gfx_draw_icon(fx + 10, fy + 12, 24, IconId::Folder);
            gfx_draw_text(fx + 42, fy + 16, pdirs[i], t.text, 8);
        }
    } else {
        gfx_fill_rect(px, by + 2, pw - 10, 22, t.surface_alt);
        gfx_draw_text(px + 26, by + 5, "NAME", t.text_muted);
        gfx_draw_text(px + pw - 166, by + 5, "SIZE", t.text_muted);
        gfx_draw_text(px + pw - 92, by + 5, "ACL", t.text_muted);

        int max_rows = (bh - 28) / 22;
        if (max_rows < 1) max_rows = 1;
        MyPcTab& mut_tab = mypc_tab();
        if (mut_tab.scroll > count - max_rows) mut_tab.scroll = count > max_rows ? count - max_rows : 0;
        if (mut_tab.scroll < 0) mut_tab.scroll = 0;

        if (count == 0) {
            gfx_draw_text(px + 10, by + 34, "(This folder is empty)", t.text_muted);
        }
        for (int r = 0; r < max_rows && mut_tab.scroll + r < count; r++) {
            int i = mut_tab.scroll + r;
            int rowy = by + 26 + r * 22;
            bool sel = (i == mut_tab.selected);
            bool hov = ui_in(ui_cursor_x, ui_cursor_y, px, rowy, pw - 10, 21);
            if (sel) gfx_fill_rect(px, rowy, pw - 10, 21, t.accent);
            else if (hov) gfx_fill_rect(px, rowy, pw - 10, 21, t.surface_hover);

            IconId ic = list[i].f->is_dir ? IconId::Folder
                      : (ends_with_ci(list[i].short_name, ".bmp") ? IconId::ImageViewer : IconId::File);
            gfx_draw_icon(px + 4, rowy + 2, 16, ic);
            uint32_t fg = sel ? 0xFFFFFFFF : t.text;
            gfx_draw_text(px + 26, rowy + 3, list[i].short_name, fg, (pw - 200) / FONT_W);

            char sz[16]; int sp = 0;
            if (list[i].f->is_dir) ui_fmt_s(sz, sp, 16, "<DIR>");
            else { ui_fmt_u(sz, sp, 16, list[i].f->size); ui_fmt_s(sz, sp, 16, " B"); }
            gfx_draw_text(px + pw - 166, rowy + 3, sz, fg);

            char acl[16]; int ap = 0;
            ui_fmt_s(acl, ap, 16, list[i].f->owner_uid == 0 ? "adm:" : "usr:");
            ui_fmt_u(acl, ap, 16, list[i].f->mode >> 4);
            ui_fmt_u(acl, ap, 16, list[i].f->mode & 0xF);
            gfx_draw_text(px + pw - 92, rowy + 3, acl, fg);
        }
        ui_scrollbar(px + pw - 8, by + 26, max_rows * 22, mut_tab.scroll, max_rows, count);
    }

    if (mypc.show_props && tab.selected >= 0 && tab.selected < count) {
        const File* sf = list[tab.selected].f;
        int bx = cx + cw - 242, pby = by + 28;
        gfx_shadow_rect(bx, pby, 230, 108);
        gfx_round_rect(bx, pby, 230, 108, 4, t.surface, t.border_focus);
        gfx_draw_text(bx + 10, pby + 8, "Details", t.accent);
        gfx_draw_text(bx + 10, pby + 28, list[tab.selected].short_name, t.text, 24);
        char pbuf[48]; int bp = 0;
        ui_fmt_s(pbuf, bp, 48, "Owner UID: "); ui_fmt_u(pbuf, bp, 48, sf->owner_uid);
        gfx_draw_text(bx + 10, pby + 48, pbuf, t.text_muted);
        bp = 0; ui_fmt_s(pbuf, bp, 48, "Size: "); ui_fmt_u(pbuf, bp, 48, sf->size); ui_fmt_s(pbuf, bp, 48, " bytes");
        gfx_draw_text(bx + 10, pby + 66, pbuf, t.text_muted);
        gfx_draw_text(bx + 10, pby + 84, fs_can_write(sf) ? "Access: Read/Write" : "Access: Read-Only", t.text);
    }

    // 6. Status footer
    gfx_fill_rect(cx, cy + ch - 24, cw, 24, t.surface_alt);
    char foot[72]; int fp = 0;
    if (tab.home && mypc.search[0] == '\0') ui_fmt_s(foot, fp, 72, "2 drives | ");
    else { ui_fmt_u(foot, fp, 72, static_cast<uint32_t>(count)); ui_fmt_s(foot, fp, 72, " items | "); }
    ui_fmt_s(foot, fp, 72, mypc.status);
    gfx_draw_text(cx + 10, cy + ch - 20, foot, t.text_muted, (cw - 88) / FONT_W);
    ui_btn(cx + cw - 68, cy + ch - 22, 26, 20, "^");
    ui_btn(cx + cw - 38, cy + ch - 22, 26, 20, "v");
}

void click_mypc(int rx, int ry, int cw, int ch) {
    mypc.focus_field = 0;
    MyPcTab& tab = mypc_tab();

    // 1. Tab Strip
    if (ry < 28) {
        int tx = 6, active_tabs = 0;
        for (int i = 0; i < MYPC_MAX_TABS; i++) if (mypc.tabs[i].used) active_tabs++;
        for (int i = 0; i < MYPC_MAX_TABS; i++) {
            if (!mypc.tabs[i].used) continue;
            if (ui_in(rx, ry, tx, 3, 128, 25)) {
                if (active_tabs > 1 && rx >= tx + 108) {
                    mypc.tabs[i].used = false;
                    if (mypc.active == i) {
                        for (int j = 0; j < MYPC_MAX_TABS; j++) if (mypc.tabs[j].used) { mypc.active = j; break; }
                    }
                } else {
                    mypc.active = i;
                }
                return;
            }
            tx += 132;
        }
        if (ui_in(rx, ry, tx, 4, 24, 22)) {
            for (int i = 0; i < MYPC_MAX_TABS; i++) {
                if (!mypc.tabs[i].used) {
                    mypc.active = i;
                    mypc.tabs[i] = {};
                    mypc.tabs[i].used = true;
                    mypc.tabs[i].home = true;
                    mypc.tabs[i].selected = -1;
                    mypc.tabs[i].hist[0].home = true;
                    mypc.tabs[i].hist_len = 1;
                    return;
                }
            }
        }
        return;
    }

    // 2. Nav & Search
    int ny = 30;
    if (ry >= ny && ry < ny + 30) {
        if (ui_in(rx, ry, 6, ny + 3, 24, 24) && tab.hist_pos > 0) {
            tab.hist_pos--;
            tab.home = tab.hist[tab.hist_pos].home;
            shell_copy(tab.path, sizeof(tab.path), tab.hist[tab.hist_pos].path);
            tab.selected = -1; tab.scroll = 0;
            return;
        }
        if (ui_in(rx, ry, 32, ny + 3, 24, 24) && tab.hist_pos + 1 < tab.hist_len) {
            tab.hist_pos++;
            tab.home = tab.hist[tab.hist_pos].home;
            shell_copy(tab.path, sizeof(tab.path), tab.hist[tab.hist_pos].path);
            tab.selected = -1; tab.scroll = 0;
            return;
        }
        if (ui_in(rx, ry, 58, ny + 3, 24, 24)) {
            if (tab.home) return;
            if (!tab.path[0]) { mypc_navigate(true, ""); return; }
            char up[FS_MAX_NAME + 1]; shell_copy(up, sizeof(up), tab.path);
            int slash = -1;
            for (int i = static_cast<int>(strlen(up)) - 1; i >= 0; i--) if (up[i] == '/') { slash = i; break; }
            if (slash >= 0) up[slash] = '\0'; else up[0] = '\0';
            mypc_navigate(false, up);
            return;
        }
        if (ui_in(rx, ry, 84, ny + 3, 24, 24)) { tab.selected = -1; shell_copy(mypc.status, sizeof(mypc.status), "Refreshed"); return; }
        if (ui_in(rx, ry, 114, ny + 3, cw - 282, 24)) { mypc_navigate(true, ""); return; }
        if (ui_in(rx, ry, cw - 162, ny + 3, 154, 24)) { mypc.focus_field = 1; return; }
        return;
    }

    // 3. Command Ribbon
    FsEntryView list[FS_MAX_FILES];
    int count = collect_dir_entries(list, FS_MAX_FILES);
    const File* sel = (tab.selected >= 0 && tab.selected < count) ? list[tab.selected].f : nullptr;
    int rby = 62;
    if (ry >= rby && ry < rby + 32) {
        if (ui_in(rx, ry, 8, rby + 4, 96, 24)) { mypc.focus_field = 2; return; }
        if (ui_in(rx, ry, 108, rby + 4, 52, 24) && mypc.new_name[0]) {
            if (tab.home) mypc_navigate(false, "");
            char full[FS_MAX_NAME + 1]; mypc_join(mypc.new_name, full, sizeof(full));
            FsStatus st = fs_write(full, "", 0);
            shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Created file" : fs_message(st));
            if (st != FsStatus::Ok) desktop_notify("This PC", fs_message(st));
            return;
        }
        if (ui_in(rx, ry, 164, rby + 4, 46, 24) && mypc.new_name[0]) {
            if (tab.home) mypc_navigate(false, "");
            char full[FS_MAX_NAME + 1]; mypc_join(mypc.new_name, full, sizeof(full));
            FsStatus st = fs_mkdir(full);
            shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Created folder" : fs_message(st));
            return;
        }
        if (ui_in(rx, ry, 214, rby + 4, 44, 24) && sel && !sel->is_dir) {
            shell_copy(mypc.clip_src, sizeof(mypc.clip_src), sel->name);
            mypc.clip_cut = false;
            shell_copy(mypc.status, sizeof(mypc.status), "Copied to clipboard");
            return;
        }
        if (ui_in(rx, ry, 262, rby + 4, 38, 24) && sel && !sel->is_dir) {
            shell_copy(mypc.clip_src, sizeof(mypc.clip_src), sel->name);
            mypc.clip_cut = true;
            shell_copy(mypc.status, sizeof(mypc.status), "Cut to clipboard");
            return;
        }
        if (ui_in(rx, ry, 304, rby + 4, 50, 24) && mypc.clip_src[0]) {
            if (tab.home) mypc_navigate(false, "");
            const char* base = mypc.clip_src;
            for (const char* p = mypc.clip_src; *p; p++) if (*p == '/') base = p + 1;
            char dst[FS_MAX_NAME + 1]; mypc_join(mypc.new_name[0] ? mypc.new_name : base, dst, sizeof(dst));
            FsStatus st = mypc.clip_cut ? fs_rename(mypc.clip_src, dst) : fs_copy(mypc.clip_src, dst);
            if (st == FsStatus::Ok && mypc.clip_cut) mypc.clip_src[0] = '\0';
            shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Pasted" : fs_message(st));
            return;
        }
        if (ui_in(rx, ry, 358, rby + 4, 38, 24) && sel && mypc.new_name[0]) {
            char dst[FS_MAX_NAME + 1]; mypc_join(mypc.new_name, dst, sizeof(dst));
            FsStatus st = fs_rename(sel->name, dst);
            shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Renamed" : fs_message(st));
            return;
        }
        if (ui_in(rx, ry, 400, rby + 4, 38, 24) && sel) {
            FsStatus st = sel->is_dir ? fs_rmdir(sel->name) : fs_remove(sel->name);
            shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Deleted" : fs_message(st));
            if (st != FsStatus::Ok) desktop_notify("Permission / FS", fs_message(st));
            mypc_tab().selected = -1;
            return;
        }
        if (ui_in(rx, ry, 442, rby + 4, 48, 24)) { mypc.sort_by_size = !mypc.sort_by_size; return; }
        if (ui_in(rx, ry, cw - 78, rby + 4, 70, 24)) { mypc.show_props = !mypc.show_props; return; }
        return;
    }

    // 4. Footer scroll
    if (ui_in(rx, ry, cw - 68, ch - 22, 26, 20)) { if (tab.scroll > 0) tab.scroll--; return; }
    if (ui_in(rx, ry, cw - 38, ch - 22, 26, 20)) { tab.scroll++; return; }

    // 5. Left Navigation Tree
    int by = 96, side_w = 148;
    if (rx < side_w && ry >= by && ry < ch - 24) {
        for (int i = 0; i < 9; i++) {
            int iy = by + 6 + i * 26 + (i >= 2 ? 4 : 0) + (i >= 6 ? 6 : 0);
            if (ui_in(rx, ry, 4, iy, side_w - 8, 24)) {
                if (MYPC_NAV[i].kind == 1) mypc_navigate(true, "");
                else if (MYPC_NAV[i].kind == 0) mypc_navigate(false, MYPC_NAV[i].path);
                else desktop_open_settings_tab(4);  // Network settings
                return;
            }
        }
        return;
    }

    // 6. Main Pane
    int px = side_w + 10;
    if (rx < px || ry < by || ry >= ch - 24) return;
    if (tab.home && mypc.search[0] == '\0') {
        if (ui_in(rx, ry, px, by + 30, 244, 72)) { mypc_navigate(false, ""); return; }
        if (ui_in(rx, ry, px + 256, by + 30, 244, 72)) { mypc_navigate(false, "system"); return; }
        const char* const pdirs[4] = {"docs", "apps", "shots", "system"};
        for (int i = 0; i < 4; i++) {
            if (ui_in(rx, ry, px + i * 124, by + 140, 116, 48)) { mypc_navigate(false, pdirs[i]); return; }
        }
        return;
    }

    int ly = by + 26;
    if (ry >= ly) {
        int idx = tab.scroll + (ry - ly) / 22;
        if (idx >= 0 && idx < count) {
            if (idx == tab.selected) {
                if (list[idx].f->is_dir) {
                    mypc_navigate(false, list[idx].f->name);
                } else if (ends_with_ci(list[idx].short_name, ".bmp")) {
                    desktop_open_image_file(list[idx].f->name);
                } else if (ends_with_ci(list[idx].short_name, ".elf")) {
                    int tid = -1;
                    ElfStatus st = elf_exec(list[idx].f->name, &tid);
                    shell_copy(mypc.status, sizeof(mypc.status), st == ElfStatus::Ok ? "Executed ELF" : elf_message(st));
                    desktop_notify("This PC (ELF)", mypc.status);
                } else {
                    desktop_open_editor_file(list[idx].f->name);
                }
            } else {
                tab.selected = idx;
                shell_copy(mypc.new_name, sizeof(mypc.new_name), list[idx].short_name);
            }
            if (!list[idx].f->is_dir) desktop_offer_drag(list[idx].f->name);
        }
    }
}

void key_mypc(int key) {
    if (mypc.focus_field == 1) ui_type_char(mypc.search, sizeof(mypc.search), key);
    else if (mypc.focus_field == 2) ui_type_char(mypc.new_name, sizeof(mypc.new_name), key);
}

// ============================================================================
// 2. TERMINAL (Ubuntu / Windows-style Shell with Quick Chips, Tab & Scroll)
// ============================================================================
constexpr int TERM_LINES = 48;
constexpr int TERM_COLS = 84;
const char* const term_chips[7] = {"ls", "mem", "ps", "net", "dmesg", "sectest", "help"};

struct TermState {
    char lines[TERM_LINES][TERM_COLS];
    int count;
    int col;
    int scroll;
    char input[SHELL_LINE_SIZE];
    char history[8][SHELL_LINE_SIZE];
    int hist_count, hist_sel;
} term = {};

void term_sink(char c) {
    if (c == '\r') return;
    if (c == '\b') {
        if (term.col > 0 && term.count > 0) term.lines[(term.count - 1) % TERM_LINES][--term.col] = '\0';
        return;
    }
    if (term.count == 0) term.count = 1;
    if (c == '\n' || term.col >= TERM_COLS - 1) {
        term.lines[(term.count - 1) % TERM_LINES][term.col] = '\0';
        term.count++;
        int idx = (term.count - 1) % TERM_LINES;
        term.lines[idx][0] = '\0';
        term.col = 0;
        if (c == '\n') return;
    }
    int idx = (term.count - 1) % TERM_LINES;
    term.lines[idx][term.col++] = c;
    term.lines[idx][term.col] = '\0';
}

void term_exec_cmd(const char* cmd) {
    if (!cmd || !*cmd) return;
    const char* u = auth_username();
    for (int i = 0; u[i]; i++) term_sink(u[i]);
    const char* pfx = "@trios:/";
    for (int i = 0; pfx[i]; i++) term_sink(pfx[i]);
    const char* cwd = fs_cwd();
    for (int i = 0; cwd[i]; i++) term_sink(cwd[i]);
    term_sink('$'); term_sink(' ');
    for (int i = 0; cmd[i]; i++) term_sink(cmd[i]);
    term_sink('\n');
    shell_copy(term.history[term.hist_count % 8], SHELL_LINE_SIZE, cmd);
    term.hist_count++;
    term.hist_sel = term.hist_count;
    term.scroll = 0;

    if (strcmp(cmd, "clear") == 0) {
        term.count = 0; term.col = 0;
        return;
    }
    console_set_sink(term_sink);
    shell_exec_line(cmd);
    console_set_sink(nullptr);
}

void term_tab_complete() {
    int len = static_cast<int>(strlen(term.input));
    if (len == 0) return;
    for (int i = 0; i < len; i++) if (term.input[i] == ' ') return;
    int gcnt = 0;
    const CommandGroup* const* grps = shell_groups(&gcnt);
    for (int g = 0; g < gcnt; g++) {
        for (int c = 0; c < grps[g]->count; c++) {
            const char* name = grps[g]->commands[c].name;
            if (memcmp(name, term.input, static_cast<size_t>(len)) == 0) {
                shell_copy(term.input, sizeof(term.input), name);
                int nl = static_cast<int>(strlen(term.input));
                if (nl < SHELL_LINE_SIZE - 2) { term.input[nl] = ' '; term.input[nl + 1] = '\0'; }
                return;
            }
        }
    }
}

void draw_terminal(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    for (int i = 0; i < 7; i++) {
        ui_btn(cx + 6 + i * 72, cy + 6, 68, 22, term_chips[i]);
    }
    ui_btn(cx + cw - 60, cy + 6, 26, 22, "^");
    ui_btn(cx + cw - 32, cy + 6, 26, 22, "v");

    int box_y = cy + 32, box_h = ch - 70;
    gfx_fill_rect(cx + 6, box_y, cw - 22, box_h, 0xFF0B101B);
    gfx_stroke_rect(cx + 6, box_y, cw - 22, box_h, t.border);

    int max_vis = (box_h - 10) / 16;
    int total = term.count < TERM_LINES ? term.count : TERM_LINES;
    int max_scroll = total > max_vis ? total - max_vis : 0;
    if (term.scroll > max_scroll) term.scroll = max_scroll;
    int first = total - max_vis - term.scroll;
    if (first < 0) first = 0;
    int start_abs = term.count > TERM_LINES ? term.count - TERM_LINES : 0;
    for (int r = 0; r < max_vis && first + r < total; r++) {
        const char* ln = term.lines[(start_abs + first + r) % TERM_LINES];
        bool is_prompt = (ln[0] && ui_contains_ci(ln, "@trios:/"));
        gfx_draw_text(cx + 12, box_y + 6 + r * 16, ln,
                      is_prompt ? 0xFF38BDF8 : 0xFFE2E8F0, (cw - 36) / FONT_W);
    }
    ui_scrollbar(cx + cw - 14, box_y, box_h, max_scroll - term.scroll, max_vis, total);

    char prompt_line[160]; int p = 0;
    ui_fmt_s(prompt_line, p, 160, auth_username());
    ui_fmt_s(prompt_line, p, 160, "@trios:/");
    ui_fmt_s(prompt_line, p, 160, fs_cwd());
    ui_fmt_s(prompt_line, p, 160, "$ ");
    ui_fmt_s(prompt_line, p, 160, term.input);
    ui_box(cx + 6, cy + ch - 32, cw - 134, 26, prompt_line, true);
    ui_btn(cx + cw - 122, cy + ch - 32, 56, 26, "Run", true);
    ui_btn(cx + cw - 62, cy + ch - 32, 56, 26, "Clear");
}

void click_terminal(int rx, int ry, int cw, int ch) {
    for (int i = 0; i < 7; i++) {
        if (ui_in(rx, ry, 6 + i * 72, 6, 68, 22)) {
            term_exec_cmd(term_chips[i]);
            return;
        }
    }
    if (ui_in(rx, ry, cw - 60, 6, 26, 22)) { term.scroll += 3; return; }
    if (ui_in(rx, ry, cw - 32, 6, 26, 22)) { term.scroll = term.scroll > 3 ? term.scroll - 3 : 0; return; }
    if (ui_in(rx, ry, cw - 122, ch - 32, 56, 26)) {
        term_exec_cmd(term.input);
        term.input[0] = '\0';
    } else if (ui_in(rx, ry, cw - 62, ch - 32, 56, 26)) {
        term.count = 0; term.col = 0; term.scroll = 0;
    }
}

void key_terminal(int key) {
    if (key == '\t') {
        term_tab_complete();
    } else if (key == '\n') {
        term_exec_cmd(term.input);
        term.input[0] = '\0';
    } else if (key == KEY_UP && term.hist_sel > 0 && term.hist_count - term.hist_sel < 8) {
        term.hist_sel--;
        shell_copy(term.input, sizeof(term.input), term.history[term.hist_sel % 8]);
    } else if (key == KEY_DOWN && term.hist_sel < term.hist_count) {
        term.hist_sel++;
        if (term.hist_sel == term.hist_count) term.input[0] = '\0';
        else shell_copy(term.input, sizeof(term.input), term.history[term.hist_sel % 8]);
    } else {
        ui_type_char(term.input, sizeof(term.input), key);
    }
}

// ============================================================================
// 3. WEB BROWSER (Multi-tab, HTML Reader, Redirects, Clickable Links & HTTPS Gateway)
// ============================================================================
struct BrowserLink {
    char url[128];
    char label[24];
};

struct BrowserTab {
    bool used;
    char url[128];
    char title[24];
    char body[3072];
    char status[80];
    char hist[6][128];
    int hist_len, hist_pos;
    int scroll_row;
    bool via_bridge;
    BrowserLink links[6];
    int link_count;
};

struct BrowserState {
    BrowserTab tabs[4];
    int active;
    char url_edit[128];
    bool url_focused;
    bool show_bookmarks;
    bool show_history;
} br = {};

static char br_rx[8192];

bool br_starts_ci(const char* s, const char* pre) {
    while (*pre) {
        char a = *s++, b = *pre++;
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b || !a) return false;
    }
    return true;
}

void br_url_enc(char* dst, int& pos, int cap, const char* s) {
    static const char HEX[] = "0123456789ABCDEF";
    for (int i = 0; s[i] && pos < cap - 4; i++) {
        uint8_t c = static_cast<uint8_t>(s[i]);
        bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '_' || c == '.';
        if (safe) dst[pos++] = static_cast<char>(c);
        else { dst[pos++] = '%'; dst[pos++] = HEX[c >> 4]; dst[pos++] = HEX[c & 15]; }
    }
    dst[pos] = '\0';
}

bool br_header_val(const char* hdr, const char* hend, const char* name, char* out, int cap) {
    uint32_t nlen = strlen(name);
    for (const char* p = hdr; p < hend; ) {
        const char* nl = p;
        while (nl < hend && *nl != '\n') nl++;
        if (static_cast<uint32_t>(nl - p) > nlen + 1 && br_starts_ci(p, name) && p[nlen] == ':') {
            p += nlen + 1;
            while (p < nl && (*p == ' ' || *p == '\t')) p++;
            const char* e = nl;
            while (e > p && (e[-1] == '\r' || e[-1] == ' ')) e--;
            int k = 0;
            while (p < e && k < cap - 1) out[k++] = *p++;
            out[k] = '\0';
            return true;
        }
        p = (nl < hend) ? nl + 1 : hend;
    }
    return false;
}

void br_unchunk(char* p) {
    char* r = p;
    char* w = p;
    while (*r) {
        uint32_t csz = 0;
        bool got = false;
        while ((*r >= '0' && *r <= '9') || (*r >= 'a' && *r <= 'f') || (*r >= 'A' && *r <= 'F')) {
            got = true;
            uint32_t d = (*r <= '9') ? (*r - '0') : (((*r | 32) - 'a') + 10);
            csz = (csz << 4) | d;
            r++;
        }
        if (!got) break;
        while (*r && *r != '\n') r++;
        if (*r == '\n') r++;
        if (csz == 0) break;
        for (uint32_t i = 0; i < csz && *r; i++) *w++ = *r++;
        if (*r == '\r') r++;
        if (*r == '\n') r++;
    }
    *w = '\0';
}

void br_resolve_url(const char* base, const char* ref, char* out, int cap) {
    if (memcmp(ref, "http://", 7) == 0 || memcmp(ref, "https://", 8) == 0) {
        shell_copy(out, cap, ref); return;
    }
    const char* s = base;
    int pos = 0;
    if (memcmp(s, "http://", 7) == 0) { for (int i = 0; i < 7; i++) out[pos++] = *s++; }
    else if (memcmp(s, "https://", 8) == 0) { for (int i = 0; i < 8; i++) out[pos++] = *s++; }
    while (*s && *s != '/' && pos < cap - 2) out[pos++] = *s++;
    if (ref[0] != '/' && pos < cap - 2) out[pos++] = '/';
    for (int i = 0; ref[i] && pos < cap - 1; i++) out[pos++] = ref[i];
    out[pos] = '\0';
}

void br_render_html(const char* src, BrowserTab& tab) {
    tab.link_count = 0;
    shell_copy(tab.title, sizeof(tab.title), "Web Page");
    bool looks_html = false;
    for (int i = 0; src[i] && i < 256; i++) {
        if (src[i] == '<' && (br_starts_ci(src + i, "<html") || br_starts_ci(src + i, "<!doctype") ||
                              br_starts_ci(src + i, "<head") || br_starts_ci(src + i, "<body") ||
                              br_starts_ci(src + i, "<p") || br_starts_ci(src + i, "<h1"))) {
            looks_html = true; break;
        }
    }
    if (!looks_html) {
        shell_copy(tab.body, sizeof(tab.body), src);
        return;
    }
    int bp = 0, bcap = sizeof(tab.body) - 1;
    bool skip_block = false, in_title = false, in_link = false, last_sp = true;
    int tpos = 0, lpos = 0;
    char cur_href[128] = "", cur_lbl[24] = "";

    for (const char* p = src; *p && bp < bcap; ) {
        if (br_starts_ci(p, "<!--")) {
            const char* e = p + 4;
            while (*e && !(e[0] == '-' && e[1] == '-' && e[2] == '>')) e++;
            p = *e ? e + 3 : e;
            continue;
        }
        if (*p == '<') {
            const char* gt = p + 1;
            while (*gt && *gt != '>') gt++;
            if (br_starts_ci(p + 1, "script") || br_starts_ci(p + 1, "style") || br_starts_ci(p + 1, "svg")) skip_block = true;
            else if (br_starts_ci(p + 1, "/script") || br_starts_ci(p + 1, "/style") || br_starts_ci(p + 1, "/svg")) skip_block = false;
            else if (br_starts_ci(p + 1, "title")) { in_title = true; tpos = 0; }
            else if (br_starts_ci(p + 1, "/title")) { in_title = false; }
            else if (!skip_block && (br_starts_ci(p + 1, "a ") || br_starts_ci(p + 1, "a\t"))) {
                // Extract href="..."
                cur_href[0] = '\0'; cur_lbl[0] = '\0'; lpos = 0;
                for (const char* q = p + 2; q < gt; q++) {
                    if (br_starts_ci(q, "href=")) {
                        q += 5;
                        char qt = (*q == '"' || *q == '\'') ? *q++ : '\0';
                        int k = 0;
                        while (q < gt && (qt ? *q != qt : (*q != ' ' && *q != '>'))) {
                            if (k < 127) cur_href[k++] = *q;
                            q++;
                        }
                        cur_href[k] = '\0';
                        break;
                    }
                }
                if (cur_href[0] && cur_href[0] != '#') in_link = true;
            } else if (br_starts_ci(p + 1, "/a")) {
                if (in_link && cur_lbl[0] && tab.link_count < 6) {
                    br_resolve_url(tab.url, cur_href, tab.links[tab.link_count].url, 128);
                    shell_copy(tab.links[tab.link_count].label, 24, cur_lbl);
                    tab.link_count++;
                }
                in_link = false;
            } else if (!skip_block && (br_starts_ci(p + 1, "br") || br_starts_ci(p + 1, "/p") ||
                                       br_starts_ci(p + 1, "/div") || br_starts_ci(p + 1, "/h") ||
                                       br_starts_ci(p + 1, "/li") || br_starts_ci(p + 1, "/tr"))) {
                if (bp > 0 && tab.body[bp - 1] != '\n') tab.body[bp++] = '\n';
                last_sp = true;
            } else if (!skip_block && br_starts_ci(p + 1, "li") &&
                       (p[3] == '>' || p[3] == ' ' || p[3] == '\t')) {
                if (bp > 0 && tab.body[bp - 1] != '\n') tab.body[bp++] = '\n';
                if (bp + 2 < bcap) { tab.body[bp++] = '-'; tab.body[bp++] = ' '; }
                last_sp = true;
            }
            p = *gt ? gt + 1 : gt;
            continue;
        }
        char ch = *p++;
        if (ch == '&') {
            if (br_starts_ci(p, "amp;")) { ch = '&'; p += 4; }
            else if (br_starts_ci(p, "lt;")) { ch = '<'; p += 3; }
            else if (br_starts_ci(p, "gt;")) { ch = '>'; p += 3; }
            else if (br_starts_ci(p, "quot;")) { ch = '"'; p += 5; }
            else if (br_starts_ci(p, "#39;")) { ch = '\''; p += 4; }
            else if (br_starts_ci(p, "nbsp;")) { ch = ' '; p += 5; }
        }
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
        if (static_cast<uint8_t>(ch) < 32 || static_cast<uint8_t>(ch) >= 0x7F) continue;
        if (in_title) {
            if (tpos < 23 && !(ch == ' ' && tpos == 0)) { tab.title[tpos++] = ch; tab.title[tpos] = '\0'; }
            continue;
        }
        if (skip_block) continue;
        if (in_link && lpos < 23 && !(ch == ' ' && lpos == 0)) { cur_lbl[lpos++] = ch; cur_lbl[lpos] = '\0'; }
        if (ch == ' ') {
            if (last_sp) continue;
            last_sp = true;
        } else {
            last_sp = false;
        }
        tab.body[bp++] = ch;
    }
    tab.body[bp] = '\0';
}

bool br_try_bridge_https(const char* url, BrowserTab& tab) {
    char req[320]; int p = 0;
    ui_fmt_s(req, p, sizeof(req), "http://10.0.2.2:8765/web?url=");
    br_url_enc(req, p, sizeof(req), url);
    int rlen = 0;
    if (net_http_get(req, br_rx, sizeof(br_rx), &rlen) != HttpStatus::Ok) return false;
    const char* hdr_end = nullptr;
    for (int i = 0; i + 3 < rlen; i++) {
        if (br_rx[i] == '\r' && br_rx[i+1] == '\n' && br_rx[i+2] == '\r' && br_rx[i+3] == '\n') { hdr_end = br_rx + i + 4; break; }
    }
    if (!hdr_end || !br_starts_ci(br_rx, "HTTP/1.") || br_rx[9] != '2') return false;
    tab.via_bridge = true;
    tab.link_count = 0;
    shell_copy(tab.title, sizeof(tab.title), "Web Page");
    const char* body_ptr = nullptr;
    for (const char* ln = hdr_end; *ln; ) {
        if (memcmp(ln, "BODY:\n", 6) == 0) { body_ptr = ln + 6; break; }
        const char* nl = ln; while (*nl && *nl != '\n') nl++;
        char line[180]; int k = 0;
        for (const char* q = ln; q < nl && *q != '\r' && k < 179; q++) line[k++] = *q;
        line[k] = '\0';
        if (memcmp(line, "TITLE=", 6) == 0) shell_copy(tab.title, sizeof(tab.title), line + 6);
        else if (memcmp(line, "URL=", 4) == 0) { shell_copy(tab.url, sizeof(tab.url), line + 4); shell_copy(br.url_edit, sizeof(br.url_edit), line + 4); }
        else if (memcmp(line, "STATUS=", 7) == 0) shell_copy(tab.status, sizeof(tab.status), line + 7);
        else if (memcmp(line, "LINK=", 5) == 0 && tab.link_count < 6) {
            const char* bar = nullptr;
            for (const char* q = line + 5; *q; q++) if (*q == '|') { bar = q; break; }
            if (bar) {
                int lu = static_cast<int>(bar - (line + 5));
                if (lu > 127) lu = 127;
                memcpy(tab.links[tab.link_count].url, line + 5, static_cast<size_t>(lu));
                tab.links[tab.link_count].url[lu] = '\0';
                shell_copy(tab.links[tab.link_count].label, 24, bar + 1);
                tab.link_count++;
            }
        }
        ln = *nl ? nl + 1 : nl;
    }
    shell_copy(tab.body, sizeof(tab.body), body_ptr ? body_ptr : hdr_end);
    return true;
}

void browser_load(BrowserTab& tab, const char* raw, bool push_hist) {
    char target[128];
    shell_copy(target, sizeof(target), raw);
    if (!target[0]) return;
    tab.scroll_row = 0;
    tab.via_bridge = false;
    tab.link_count = 0;
    if (strcmp(target, "about:home") == 0) {
        shell_copy(tab.url, sizeof(tab.url), "about:home");
        shell_copy(tab.title, sizeof(tab.title), "Home");
        shell_copy(br.url_edit, sizeof(br.url_edit), "about:home");
        shell_copy(tab.status, sizeof(tab.status), "Local Start Page");
        return;
    }
    bool has_dot = false, has_space = false;
    bool has_proto = (memcmp(target, "http://", 7) == 0 || memcmp(target, "https://", 8) == 0);
    for (int i = 0; target[i]; i++) { if (target[i] == '.') has_dot = true; if (target[i] == ' ') has_space = true; }
    if (!has_proto && (!has_dot || has_space)) {
        char q[128]; int qp = 0;
        ui_fmt_s(q, qp, 128, "https://html.duckduckgo.com/html/?q=");
        for (int i = 0; target[i] && qp < 126; i++) q[qp++] = (target[i] == ' ') ? '+' : target[i];
        q[qp] = '\0';
        shell_copy(target, sizeof(target), q);
    } else if (!has_proto) {
        char u[128]; int up = 0;
        ui_fmt_s(u, up, 128, "http://"); ui_fmt_s(u, up, 128, target);
        shell_copy(target, sizeof(target), u);
    }

    shell_copy(tab.url, sizeof(tab.url), target);
    shell_copy(br.url_edit, sizeof(br.url_edit), target);
    if (push_hist && tab.hist_len < 6) {
        tab.hist_pos = tab.hist_len;
        shell_copy(tab.hist[tab.hist_len++], 128, target);
    }
    fs_append("browser_hist.txt", target, strlen(target));
    fs_append("browser_hist.txt", "\n", 1);

    HttpStatus st = HttpStatus::Ok;
    for (int hop = 0; hop < 3; hop++) {
        if (memcmp(target, "https://", 8) == 0) {
            if (br_try_bridge_https(target, tab)) return;
            st = HttpStatus::TlsUnsupported;
            break;
        }
        int rlen = 0;
        st = net_http_get(target, br_rx, sizeof(br_rx), &rlen);
        if (st != HttpStatus::Ok) break;

        // Parse HTTP response status & headers
        char* body = br_rx;
        char* hdr_end = nullptr;
        for (int i = 0; i + 3 < rlen; i++) {
            if (br_rx[i] == '\r' && br_rx[i+1] == '\n' && br_rx[i+2] == '\r' && br_rx[i+3] == '\n') {
                hdr_end = br_rx + i;
                body = br_rx + i + 4;
                break;
            }
        }
        if (!hdr_end) {
            shell_copy(tab.status, sizeof(tab.status), "200 OK");
            br_render_html(br_rx, tab);
            return;
        }
        // Status line
        char sline[40]; int sp = 0;
        for (const char* q = br_rx; q < hdr_end && *q != '\r' && *q != '\n' && sp < 39; q++) sline[sp++] = *q;
        sline[sp] = '\0';
        const char* code_str = sline;
        for (const char* q = sline; *q; q++) if (*q == ' ') { code_str = q + 1; break; }
        shell_copy(tab.status, sizeof(tab.status), code_str);

        if (code_str[0] == '3' && (code_str[1] == '0') &&
            (code_str[2] == '1' || code_str[2] == '2' || code_str[2] == '3' || code_str[2] == '7' || code_str[2] == '8')) {
            char loc[128] = "";
            if (br_header_val(br_rx, hdr_end, "Location", loc, sizeof(loc)) && loc[0]) {
                br_resolve_url(target, loc, target, sizeof(target));
                shell_copy(tab.url, sizeof(tab.url), target);
                shell_copy(br.url_edit, sizeof(br.url_edit), target);
                continue;
            }
        }
        char te[32] = "";
        if (br_header_val(br_rx, hdr_end, "Transfer-Encoding", te, sizeof(te)) && br_starts_ci(te, "chunked")) {
            br_unchunk(body);
        }
        br_render_html(body, tab);
        return;
    }

    shell_copy(tab.title, sizeof(tab.title), "Error");
    shell_copy(tab.status, sizeof(tab.status), net_http_message(st));
    int bp = 0;
    ui_fmt_s(tab.body, bp, sizeof(tab.body), "Unable to load: ");
    ui_fmt_s(tab.body, bp, sizeof(tab.body), target);
    ui_fmt_s(tab.body, bp, sizeof(tab.body), "\nReason: ");
    ui_fmt_s(tab.body, bp, sizeof(tab.body), net_http_message(st));
    if (st == HttpStatus::TlsUnsupported) {
        ui_fmt_s(tab.body, bp, sizeof(tab.body),
                 "\n\nFix: Run 'python tools/alex_bridge.py' on host to unlock HTTPS + Web Search,\n"
                 "or use native HTTP sites: http://example.com, http://info.cern.ch, http://wttr.in/?format=3");
    }
}

void draw_browser(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    int tx = cx + 8;
    for (int i = 0; i < 4; i++) {
        if (!br.tabs[i].used) continue;
        const char* tlbl = br.tabs[i].title[0] ? br.tabs[i].title : "Tab";
        ui_btn(tx, cy + 6, 92, 24, tlbl, i == br.active);
        tx += 96;
    }
    ui_btn(tx, cy + 6, 26, 24, "+");
    ui_btn(cx + cw - 110, cy + 6, 70, 24, "Home");
    ui_btn(cx + cw - 36, cy + 6, 28, 24, "x", false, true);

    int ny = cy + 36;
    ui_btn(cx + 8, ny, 34, 24, "<");
    ui_btn(cx + 46, ny, 34, 24, ">");
    ui_btn(cx + 84, ny, 44, 24, "Rel");
    ui_box(cx + 132, ny, cw - 344, 24, br.url_edit, br.url_focused, false, "Search or URL (http/https)...");
    ui_btn(cx + cw - 206, ny, 40, 24, "Go", true);
    ui_btn(cx + cw - 162, ny, 36, 24, "BM");
    ui_btn(cx + cw - 122, ny, 56, 24, "Save");
    ui_btn(cx + cw - 62, ny, 54, 24, "Hist", false, false, br.show_history);

    BrowserTab& tab = br.tabs[br.active];
    bool show_links = (!br.show_history && !br.show_bookmarks && strcmp(tab.url, "about:home") != 0 && tab.link_count > 0);
    int view_h = ch - (show_links ? 130 : 100);
    gfx_round_rect(cx + 8, cy + 68, cw - 24, view_h, 3, t.surface_alt, t.border);

    if (!br.show_history && !br.show_bookmarks && strcmp(tab.url, "about:home") == 0) {
        gfx_draw_text_2x(cx + 24, cy + 86, "TriOS Web Browser", t.accent);
        gfx_draw_text(cx + 24, cy + 126, "Native IPv4 + DNS + TCP HTTP/1.1 client (+ Host HTTPS Bridge)", t.text);
        NetStats ns = net_stats();
        char ninfo[72]; int np = 0;
        ui_fmt_s(ninfo, np, 72, "NIC: "); ui_fmt_s(ninfo, np, 72, ns.link_up ? "e1000 Online" : "Offline");
        ui_fmt_s(ninfo, np, 72, "   IP: ");
        char ip[16]; net_format_ipv4(ns.ip, ip, sizeof(ip));
        ui_fmt_s(ninfo, np, 72, ip);
        ui_fmt_s(ninfo, np, 72, "   Bridge: ");
        ui_fmt_s(ninfo, np, 72, alex_online() ? "Connected" : "Off");
        gfx_draw_text(cx + 24, cy + 150, ninfo, t.text_muted);

        gfx_draw_text(cx + 24, cy + 186, "Quick Sites & Search:", t.text);
        ui_btn(cx + 24,  cy + 208, 162, 28, "example.com", true);
        ui_btn(cx + 194, cy + 208, 162, 28, "info.cern.ch");
        ui_btn(cx + 364, cy + 208, 162, 28, "Live Weather");
        ui_btn(cx + 534, cy + 208, 162, 28, "Web Search");
        gfx_draw_text(cx + 24, cy + 256, "Tip: Click URL bar above, type any http:// URL or search query, and press Enter.", t.text_muted);
    } else {
        const char* src = tab.body;
        if (br.show_history) {
            const File* hf = fs_find("browser_hist.txt");
            src = (hf && hf->data) ? hf->data : "(No browsing history yet)";
        } else if (br.show_bookmarks) {
            const File* bf = fs_find("bookmarks.txt");
            src = (bf && bf->data) ? bf->data : "(No bookmarks yet - click BM to save current URL)";
        }
        int max_cols = (cw - 44) / FONT_W;
        int max_rows = (view_h - 14) / 16;
        if (max_rows < 1) max_rows = 1;
        int row = 0, col = 0, drawn = 0;
        char line[96];
        for (int i = 0; src[i]; i++) {
            char c = src[i];
            if (c == '\r') continue;
            if (c == '\n' || col >= max_cols || col >= 94) {
                line[col] = '\0';
                if (row >= tab.scroll_row && drawn < max_rows) {
                    gfx_draw_text(cx + 16, cy + 76 + drawn * 16, line, t.text);
                    drawn++;
                }
                row++; col = 0;
                if (c == '\n') continue;
            }
            if (c >= ' ' && c < 0x7F) line[col++] = c;
        }
        if (col > 0) {
            line[col] = '\0';
            if (row >= tab.scroll_row && drawn < max_rows) {
                gfx_draw_text(cx + 16, cy + 76 + drawn * 16, line, t.text);
            }
            row++;
        }
        ui_scrollbar(cx + cw - 14, cy + 68, view_h, tab.scroll_row, max_rows, row);

        if (show_links) {
            int lky = cy + 68 + view_h + 4;
            int lx = cx + 8;
            for (int i = 0; i < tab.link_count && lx + 108 <= cx + cw - 8; i++) {
                ui_btn(lx, lky, 108, 22, tab.links[i].label);
                lx += 112;
            }
        }
    }

    ui_btn(cx + 8, cy + ch - 26, 86, 20, "Bookmarks", false, false, br.show_bookmarks);
    ui_btn(cx + 98, cy + ch - 26, 94, 20, "Clear Data");
    ui_btn(cx + cw - 62, cy + ch - 26, 24, 20, "^");
    ui_btn(cx + cw - 34, cy + ch - 26, 24, 20, "v");
    bool is_https = (memcmp(tab.url, "https://", 8) == 0);
    bool is_local = (strcmp(tab.url, "about:home") == 0);
    const char* proto_tag = is_local ? "[LOCAL]" : (tab.via_bridge ? "[HTTPS->Bridge]" : (is_https ? "[HTTPS N/A]" : "[HTTP]"));
    uint32_t proto_col = (is_local || tab.via_bridge) ? t.success : (is_https ? t.danger : t.warning);
    gfx_draw_text(cx + 200, cy + ch - 24, proto_tag, proto_col);
    gfx_draw_text(cx + 328, cy + ch - 24, tab.status, t.text_muted, (cw - 398) / FONT_W);
}

void click_browser(int rx, int ry, int cw, int ch) {
    br.url_focused = false;
    int tx = 8;
    for (int i = 0; i < 4; i++) {
        if (!br.tabs[i].used) continue;
        if (ui_in(rx, ry, tx, 6, 92, 24)) {
            br.active = i;
            shell_copy(br.url_edit, sizeof(br.url_edit), br.tabs[i].url);
            return;
        }
        tx += 96;
    }
    if (ui_in(rx, ry, tx, 6, 26, 24)) {
        for (int i = 0; i < 4; i++) {
            if (!br.tabs[i].used) {
                br.tabs[i] = {}; br.tabs[i].used = true;
                br.active = i;
                browser_load(br.tabs[i], "about:home", false);
                return;
            }
        }
        return;
    }
    BrowserTab& tab = br.tabs[br.active];
    if (ui_in(rx, ry, cw - 110, 6, 70, 24)) {
        br.show_bookmarks = br.show_history = false;
        browser_load(tab, "about:home", false);
        return;
    }
    if (ui_in(rx, ry, cw - 36, 6, 28, 24)) {
        int used_cnt = 0;
        for (int i = 0; i < 4; i++) if (br.tabs[i].used) used_cnt++;
        if (used_cnt > 1) {
            br.tabs[br.active].used = false;
            for (int i = 0; i < 4; i++) if (br.tabs[i].used) { br.active = i; break; }
            shell_copy(br.url_edit, sizeof(br.url_edit), br.tabs[br.active].url);
        }
        return;
    }

    int ny = 36;
    if (ui_in(rx, ry, 8, ny, 34, 24) && tab.hist_pos > 0) {
        browser_load(tab, tab.hist[--tab.hist_pos], false); return;
    }
    if (ui_in(rx, ry, 46, ny, 34, 24) && tab.hist_pos + 1 < tab.hist_len) {
        browser_load(tab, tab.hist[++tab.hist_pos], false); return;
    }
    if (ui_in(rx, ry, 84, ny, 44, 24)) {
        browser_load(tab, br.url_edit, false); return;
    }
    if (ui_in(rx, ry, 132, ny, cw - 344, 24)) { br.url_focused = true; return; }
    if (ui_in(rx, ry, cw - 206, ny, 40, 24)) {
        br.show_bookmarks = br.show_history = false;
        browser_load(tab, br.url_edit, true);
        return;
    }
    if (ui_in(rx, ry, cw - 162, ny, 36, 24)) {
        fs_append("bookmarks.txt", tab.url, strlen(tab.url));
        fs_append("bookmarks.txt", "\n", 1);
        shell_copy(tab.status, sizeof(tab.status), "Bookmarked");
        return;
    }
    if (ui_in(rx, ry, cw - 122, ny, 56, 24)) {
        fs_write("download.txt", tab.body, strlen(tab.body));
        shell_copy(tab.status, sizeof(tab.status), "Saved page to download.txt");
        return;
    }
    if (ui_in(rx, ry, cw - 62, ny, 54, 24)) {
        br.show_history = !br.show_history; br.show_bookmarks = false; tab.scroll_row = 0; return;
    }
    if (!br.show_history && !br.show_bookmarks && strcmp(tab.url, "about:home") == 0) {
        if (ui_in(rx, ry, 24,  208, 162, 28)) { browser_load(tab, "http://example.com", true); return; }
        if (ui_in(rx, ry, 194, 208, 162, 28)) { browser_load(tab, "http://info.cern.ch", true); return; }
        if (ui_in(rx, ry, 364, 208, 162, 28)) { browser_load(tab, "http://wttr.in/?format=3", true); return; }
        if (ui_in(rx, ry, 534, 208, 162, 28)) { browser_load(tab, "https://html.duckduckgo.com/html/?q=TriOS", true); return; }
    } else if (!br.show_history && !br.show_bookmarks && tab.link_count > 0) {
        int view_h = ch - 130;
        int lky = 68 + view_h + 4;
        int lx = 8;
        for (int i = 0; i < tab.link_count && lx + 108 <= cw - 8; i++) {
            if (ui_in(rx, ry, lx, lky, 108, 22)) {
                char u[128]; shell_copy(u, sizeof(u), tab.links[i].url);
                browser_load(tab, u, true);
                return;
            }
            lx += 112;
        }
    }
    if (ui_in(rx, ry, cw - 62, ch - 26, 24, 20)) { if (tab.scroll_row > 0) tab.scroll_row -= 3; if (tab.scroll_row < 0) tab.scroll_row = 0; return; }
    if (ui_in(rx, ry, cw - 34, ch - 26, 24, 20)) { tab.scroll_row += 3; return; }
    if (ui_in(rx, ry, 8, ch - 26, 86, 20)) {
        br.show_bookmarks = !br.show_bookmarks; br.show_history = false; tab.scroll_row = 0; return;
    }
    if (ui_in(rx, ry, 98, ch - 26, 94, 20)) {
        fs_remove("browser_hist.txt"); fs_remove("bookmarks.txt");
        shell_copy(tab.status, sizeof(tab.status), "Cleared history & bookmarks");
    }
}

void key_browser(int key) {
    BrowserTab& tab = br.tabs[br.active];
    if (!br.url_focused) {
        if (key == KEY_DOWN) tab.scroll_row += 2;
        else if (key == KEY_UP && tab.scroll_row > 0) { tab.scroll_row -= 2; if (tab.scroll_row < 0) tab.scroll_row = 0; }
        return;
    }
    if (key == '\n') {
        br.show_bookmarks = br.show_history = false;
        browser_load(tab, br.url_edit, true);
    } else {
        ui_type_char(br.url_edit, sizeof(br.url_edit), key);
    }
}

// ============================================================================
// 4. TEXT EDITOR & 5. CALCULATOR
// ============================================================================
struct EditorState {
    char path[FS_MAX_NAME + 1];
    char text[1024];
    char status[48];
    int focus;  // 0 = text, 1 = path
} ed = {};

void editor_open_path(const char* path) {
    shell_copy(ed.path, sizeof(ed.path), path);
    const File* f = fs_find(path);
    if (!f || f->is_dir) {
        ed.text[0] = '\0';
        shell_copy(ed.status, sizeof(ed.status), f ? "Is a directory" : "New file");
        return;
    }
    if (!fs_can_read(f)) {
        ed.text[0] = '\0';
        shell_copy(ed.status, sizeof(ed.status), "Permission denied");
        return;
    }
    uint32_t cpy = f->size < sizeof(ed.text) - 1 ? f->size : sizeof(ed.text) - 1;
    if (cpy > 0) memcpy(ed.text, f->data, cpy);
    ed.text[cpy] = '\0';
    shell_copy(ed.status, sizeof(ed.status), "Loaded");
}

void draw_editor(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    ui_box(cx + 8, cy + 8, cw - 208, 24, ed.path, ed.focus == 1);
    ui_btn(cx + cw - 194, cy + 8, 56, 24, "Open");
    ui_btn(cx + cw - 134, cy + 8, 60, 24, "Save", true);
    ui_btn(cx + cw - 70, cy + 8, 62, 24, "Clear");

    gfx_round_rect(cx + 8, cy + 40, cw - 16, ch - 68, 3, t.surface_alt,
                   ed.focus == 0 ? t.border_focus : t.border);
    int row = 0, col = 0, max_c = (cw - 28) / FONT_W;
    char line[96];
    for (int i = 0; ed.text[i] && row < (ch - 82) / 16; i++) {
        if (ed.text[i] == '\n' || col >= max_c || col >= 94) {
            line[col] = '\0';
            gfx_draw_text(cx + 14, cy + 48 + row * 16, line, t.text);
            row++; col = 0;
            if (ed.text[i] == '\n') continue;
        }
        line[col++] = ed.text[i];
    }
    line[col] = '\0';
    gfx_draw_text(cx + 14, cy + 48 + row * 16, line, t.text);
    if (ed.focus == 0) gfx_fill_rect(cx + 14 + col * FONT_W, cy + 48 + row * 16, 2, 14, t.accent);
    gfx_draw_text(cx + 10, cy + ch - 22, ed.status, t.text_muted);
}

void click_editor(int rx, int ry, int cw, int ch) {
    (void)ch;
    if (ui_in(rx, ry, 8, 8, cw - 208, 24)) { ed.focus = 1; return; }
    if (ui_in(rx, ry, cw - 194, 8, 56, 24)) { editor_open_path(ed.path); return; }
    if (ui_in(rx, ry, cw - 134, 8, 60, 24)) {
        FsStatus st = fs_write(ed.path, ed.text, strlen(ed.text));
        shell_copy(ed.status, sizeof(ed.status), st == FsStatus::Ok ? "Saved" : fs_message(st));
        return;
    }
    if (ui_in(rx, ry, cw - 70, 8, 62, 24)) { ed.text[0] = '\0'; return; }
    ed.focus = 0;
}

void key_editor(int key) {
    if (ed.focus == 1) { ui_type_char(ed.path, sizeof(ed.path), key); return; }
    int len = static_cast<int>(strlen(ed.text));
    if (key == '\b' && len > 0) ed.text[len - 1] = '\0';
    else if ((key == '\n' || (key >= ' ' && key < 0x7F)) && len < static_cast<int>(sizeof(ed.text)) - 1) {
        ed.text[len] = static_cast<char>(key);
        ed.text[len + 1] = '\0';
    }
}

struct CalcState {
    char display[32];
    int acc;
    char op;
    bool reset_next;
} calc = {};

bool calc_parse_i32(const char* s, int& out) {
    if (!s || !*s) return false;
    bool neg = false;
    int i = 0;
    if (s[0] == '-') { neg = true; i = 1; }
    if (s[i] < '0' || s[i] > '9') return false;
    int acc = 0;
    for (; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        int d = s[i] - '0';
        if (acc > 214748364 || (acc == 214748364 && d > (neg ? 8 : 7))) return false;
        acc = acc * 10 + d;
    }
    out = neg ? -acc : acc;
    return true;
}

void calc_press(char c) {
    if (c == 'C') { calc = {}; shell_copy(calc.display, 32, "0"); return; }
    if (c >= '0' && c <= '9') {
        if (calc.reset_next || strcmp(calc.display, "0") == 0) {
            calc.display[0] = c; calc.display[1] = '\0';
            calc.reset_next = false;
        } else {
            ui_type_char(calc.display, sizeof(calc.display), c);
        }
        return;
    }
    int val = 0;
    if (!calc_parse_i32(calc.display, val)) { shell_copy(calc.display, 32, "Err"); return; }
    bool is_op = (c == '+' || c == '-' || c == '*' || c == '/');
    if (!is_op && c != '=') return;
    // A pending operator is applied first, so "12*3+4=" evaluates left to right like a desk calculator.
    if (calc.op && !(is_op && calc.reset_next)) {
        int res = 0, rem = 0;
        MathStatus st = MATH_OK;
        if (calc.op == '+') st = asm_add(calc.acc, val, &res);
        else if (calc.op == '-') st = asm_sub(calc.acc, val, &res);
        else if (calc.op == '*') st = asm_mul(calc.acc, val, &res);
        else if (calc.op == '/') st = asm_div(calc.acc, val, &res, &rem);
        calc.op = 0; calc.reset_next = true;
        if (st == MATH_DIVIDE_BY_ZERO) { shell_copy(calc.display, 32, "Div/0"); return; }
        if (st == MATH_OVERFLOW) { shell_copy(calc.display, 32, "Overflow"); return; }
        int p = 0;
        uint32_t mag = res < 0 ? static_cast<uint32_t>(-static_cast<int64_t>(res)) : static_cast<uint32_t>(res);
        if (res < 0) calc.display[p++] = '-';
        ui_fmt_u(calc.display, p, 32, mag);
        val = res;
    }
    if (is_op) { calc.acc = val; calc.op = c; calc.reset_next = true; }
}

const char calc_keys[16] = {'7','8','9','/','4','5','6','*','1','2','3','-','C','0','=','+'};

void draw_calc(int cx, int cy, int cw, int ch) {
    (void)ch;
    const Theme& t = gfx_theme();
    gfx_round_rect(cx + 12, cy + 12, cw - 24, 42, 4, t.surface_alt, t.border);
    gfx_draw_text_2x(cx + 20, cy + 18, calc.display, t.text);
    int bw = (cw - 36) / 4, bh = 40;
    for (int i = 0; i < 16; i++) {
        int r = i / 4, c = i % 4;
        char lbl[2] = {calc_keys[i], '\0'};
        bool is_op = (c == 3 || calc_keys[i] == '=');
        ui_btn(cx + 12 + c * (bw + 4), cy + 64 + r * (bh + 6), bw, bh, lbl,
               calc_keys[i] == '=', calc_keys[i] == 'C', is_op);
    }
}

void click_calc(int rx, int ry, int cw, int ch) {
    (void)ch;
    int bw = (cw - 36) / 4, bh = 40;
    for (int i = 0; i < 16; i++) {
        int r = i / 4, c = i % 4;
        if (ui_in(rx, ry, 12 + c * (bw + 4), 64 + r * (bh + 6), bw, bh)) {
            calc_press(calc_keys[i]);
            return;
        }
    }
}
}  // namespace

// Alex dictation: append printable text to the editor buffer (bounded), never into the terminal.
int editor_append(const char* text) {
    int len = static_cast<int>(strlen(ed.text)), added = 0;
    if (len > 0 && ed.text[len - 1] != '\n' && ed.text[len - 1] != ' ' && len < static_cast<int>(sizeof(ed.text)) - 1)
        ed.text[len++] = ' ';
    for (const char* c = text; *c && len < static_cast<int>(sizeof(ed.text)) - 1; c++)
        if (*c >= ' ' && *c < 0x7F) { ed.text[len++] = *c; added++; }
    ed.text[len] = '\0';
    ed.focus = 0;
    shell_copy(ed.status, sizeof(ed.status), "Dictated by Alex");
    return added;
}

void apps_init_state() {
    shell_copy(mypc.status, sizeof(mypc.status), "Click a drive or folder to explore");
    mypc_tab().home = true;
    mypc_tab().selected = -1;
    term_sink('T'); term_sink('r'); term_sink('i'); term_sink('O'); term_sink('S');
    term_sink(' '); term_sink('T'); term_sink('e'); term_sink('r'); term_sink('m');
    term_sink('i'); term_sink('n'); term_sink('a'); term_sink('l'); term_sink('\n');
    br.tabs[0].used = true;
    browser_load(br.tabs[0], "about:home", false);
    editor_open_path("welcome.txt");
    shell_copy(calc.display, 32, "0");
    sys_apps_init();
}

void desktop_open_editor_file(const char* path) {
    editor_open_path(path);
    desktop_open_app(AppId::Editor);
}

void desktop_open_mypc_dir(const char* path) {
    mypc_navigate(false, path ? path : "");
    desktop_open_app(AppId::MyPC);
}

void desktop_terminal_run(const char* cmd) {
    desktop_open_app(AppId::Terminal);
    term_exec_cmd(cmd);
}

void desktop_terminal_capture(const char* cmd, char* out, int cap) {
    int before = term.count;
    desktop_terminal_run(cmd);
    // Join the output lines the command produced (newest last) into one short summary.
    int first = before + 1;  // line after the echoed prompt
    if (term.count - first > TERM_LINES - 1) first = term.count - (TERM_LINES - 1);
    int p = 0;
    out[0] = '\0';
    for (int n = first; n <= term.count; n++) {
        const char* ln = term.lines[(n - 1) % TERM_LINES];
        if (!ln[0] || ui_contains_ci(ln, "@trios:/")) continue;
        if (p) ui_fmt_s(out, p, cap, "; ");
        ui_fmt_s(out, p, cap, ln);
    }
}

const char* desktop_calc_sequence(const char* keys) {
    desktop_open_app(AppId::Calc);
    for (int i = 0; keys && keys[i]; i++) calc_press(keys[i]);  // the same path as clicking the keypad
    return calc.display;
}

void desktop_open_browser_url(const char* url) {
    browser_load(br.tabs[br.active], url, true);
    desktop_open_app(AppId::Browser);
}

void app_draw(const Window& win, int cx, int cy, int cw, int ch) {
    switch (win.app) {
        case AppId::MyPC:     draw_mypc(cx, cy, cw, ch); break;
        case AppId::Terminal: draw_terminal(cx, cy, cw, ch); break;
        case AppId::Browser:  draw_browser(cx, cy, cw, ch); break;
        case AppId::Editor:   draw_editor(cx, cy, cw, ch); break;
        case AppId::Calc:     draw_calc(cx, cy, cw, ch); break;
        case AppId::Assistant: alex_draw(cx, cy, cw, ch); break;
        case AppId::Diagnostics: diag_draw(cx, cy, cw, ch); break;
        default: sys_app_draw(win, cx, cy, cw, ch); break;
    }
}

void app_click(const Window& win, int rx, int ry, int cw, int ch, bool right_btn) {
    (void)right_btn;
    switch (win.app) {
        case AppId::MyPC:     click_mypc(rx, ry, cw, ch); break;
        case AppId::Terminal: click_terminal(rx, ry, cw, ch); break;
        case AppId::Browser:  click_browser(rx, ry, cw, ch); break;
        case AppId::Editor:   click_editor(rx, ry, cw, ch); break;
        case AppId::Calc:     click_calc(rx, ry, cw, ch); break;
        case AppId::Assistant: alex_click(rx, ry, cw, ch); break;
        case AppId::Diagnostics: diag_click(rx, ry, cw, ch); break;
        default: sys_app_click(win, rx, ry, cw, ch, right_btn); break;
    }
}

// Text an app puts on the clipboard for Ctrl+C (nullptr = nothing to copy).
const char* app_copy_text(AppId app, char* buf, int cap) {
    switch (app) {
        case AppId::Editor: return ed.text;
        case AppId::Calc: return calc.display;
        case AppId::Browser: return br.tabs[br.active].url;
        case AppId::Terminal:
            for (int n = term.count; n > 0 && n > term.count - TERM_LINES; n--) {
                const char* ln = term.lines[(n - 1) % TERM_LINES];
                if (ln[0] && !ui_contains_ci(ln, "@trios:/")) { shell_copy(buf, cap, ln); return buf; }
            }
            return nullptr;
        case AppId::MyPC: {
            FsEntryView list[FS_MAX_FILES];
            int count = collect_dir_entries(list, FS_MAX_FILES);
            const MyPcTab& tab = mypc_tab();
            return tab.selected >= 0 && tab.selected < count ? list[tab.selected].f->name : nullptr;
        }
        default: return nullptr;
    }
}

void app_key(const Window& win, int key) {
    if (key == (KEY_CTRL | 'c')) {
        char buf[CLIP_TEXT];
        const char* s = app_copy_text(win.app, buf, sizeof(buf));
        if (s && *s) { clip_copy(win.app, s); desktop_notify("Copied", s); }
        return;
    }
    if (key == (KEY_CTRL | 'v')) {
        // Paste = replay the text through the app's own key path, so every input box gets it.
        const char* s = clip_paste(win.app);
        for (int i = 0; s && s[i]; i++) {
            if (s[i] >= ' ' && s[i] < 0x7F) app_key(win, s[i]);
        }
        return;
    }
    switch (win.app) {
        case AppId::MyPC:     key_mypc(key); break;
        case AppId::Terminal: key_terminal(key); break;
        case AppId::Browser:  key_browser(key); break;
        case AppId::Editor:   key_editor(key); break;
        case AppId::Assistant: alex_key(key); break;
        case AppId::Diagnostics: diag_key(key); break;
        case AppId::Calc:
            if (key == '\n') calc_press('=');
            else if (key == '\b') calc_press('C');
            else calc_press(static_cast<char>(key));
            break;
        default: sys_app_key(win, key); break;
    }
}

void app_drop(const Window& win, const char* path) {
    switch (win.app) {
        case AppId::Editor: desktop_open_editor_file(path); break;
        case AppId::ImageViewer:
            if (ends_with_ci(path, ".bmp")) desktop_open_image_file(path);
            else desktop_notify("Image Viewer", "Only .bmp images can be opened");
            break;
        case AppId::Terminal:
        case AppId::Assistant:
            for (int i = 0; path[i]; i++) app_key(win, path[i]);  // drop inserts the path as text
            break;
        default: desktop_notify("Drop not supported", path); break;
    }
}
