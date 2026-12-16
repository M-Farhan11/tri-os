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
// 1. MY PC (File Explorer with Sidebar, Breadcrumbs, Scroll & File Ops)
// ============================================================================
struct MyPcState {
    char path[FS_MAX_NAME + 1];
    char search[32];
    char new_name[32];
    char clip_src[FS_MAX_NAME + 1];
    bool clip_cut;
    int selected;       // index in filtered view
    int scroll;
    int focus_field;    // 0 = none, 1 = search, 2 = new_name
    bool sort_by_size;
    bool show_props;
    char status[64];
} mypc = {};

const char* const mypc_places[5][2] = {
    {"Home (/)", ""},
    {"docs",     "docs"},
    {"apps",     "apps"},
    {"shots",    "shots"},
    {"system",   "system"},
};

struct FsEntryView {
    const File* f;
    char short_name[FS_MAX_NAME + 1];
};

int collect_dir_entries(FsEntryView* out, int cap) {
    int n = 0;
    uint32_t plen = strlen(mypc.path);
    for (int i = 0; i < FS_MAX_FILES && n < cap; i++) {
        const File* f = fs_slot(i);
        if (!f) continue;
        const char* disp = nullptr;
        if (plen == 0) {
            bool has_slash = false;
            for (const char* p = f->name; *p; p++) if (*p == '/') { has_slash = true; break; }
            if (!has_slash) disp = f->name;
        } else if (memcmp(f->name, mypc.path, plen) == 0 && f->name[plen] == '/') {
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
    int pos = 0;
    if (mypc.path[0]) { ui_fmt_s(out, pos, cap, mypc.path); ui_fmt_s(out, pos, cap, "/"); }
    ui_fmt_s(out, pos, cap, name);
}

void draw_mypc(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    // Drive & storage header
    uint32_t used_s = fs_disk_used_sectors(), tot_s = fs_disk_total_sectors();
    int pct = tot_s > 0 ? static_cast<int>((used_s * 100u) / tot_s) : 0;
    char dinfo[72]; int p = 0;
    ui_fmt_s(dinfo, p, 72, ata_ready() ? "Local Disk (C:) TRFS v2  " : "RAM Disk (C:)  ");
    ui_fmt_u(dinfo, p, 72, used_s / 2); ui_fmt_s(dinfo, p, 72, " / ");
    ui_fmt_u(dinfo, p, 72, tot_s / 2); ui_fmt_s(dinfo, p, 72, " KB");
    gfx_round_rect(cx + 8, cy + 8, cw - 16, 28, 3, t.surface_alt, t.border);
    gfx_draw_text(cx + 16, cy + 14, dinfo, t.text);
    ui_bar(cx + cw - 140, cy + 15, 120, 14, pct, t.accent);

    // Quick-Access Sidebar (Ubuntu / Windows Explorer style)
    int side_w = 114;
    gfx_round_rect(cx + 8, cy + 42, side_w, ch - 72, 3, t.surface_alt, t.border);
    gfx_draw_text(cx + 14, cy + 48, "Places", t.text_muted);
    for (int i = 0; i < 5; i++) {
        bool cur = (strcmp(mypc.path, mypc_places[i][1]) == 0);
        ui_btn(cx + 12, cy + 68 + i * 28, side_w - 8, 24, mypc_places[i][0], false, false, cur);
    }

    int px = cx + 128, pw = cw - 136;
    // Navigation + Search bar
    ui_btn(px, cy + 42, 38, 24, "Up");
    char path_disp[64]; int pp = 0;
    ui_fmt_s(path_disp, pp, 64, "/"); ui_fmt_s(path_disp, pp, 64, mypc.path);
    gfx_round_rect(px + 44, cy + 42, pw - 196, 24, 3, t.surface_alt, t.border);
    gfx_draw_text(px + 52, cy + 46, path_disp, t.text, (pw - 210) / FONT_W);
    ui_box(px + pw - 146, cy + 42, 146, 24, mypc.search, mypc.focus_field == 1);

    // Compact action toolbar
    int ty = cy + 72;
    ui_box(px, ty, 108, 24, mypc.new_name, mypc.focus_field == 2);
    ui_btn(px + 112, ty, 52, 24, "+File", true);
    ui_btn(px + 168, ty, 48, 24, "+Dir");
    ui_btn(px + 220, ty, 44, 24, "Copy");
    ui_btn(px + 268, ty, 38, 24, "Cut");
    ui_btn(px + 310, ty, 50, 24, "Paste");
    ui_btn(px + 364, ty, 40, 24, "Ren");
    ui_btn(px + 408, ty, 40, 24, "Del", false, true);
    ui_btn(px + 452, ty, 48, 24, mypc.sort_by_size ? "Size" : "Name");
    ui_btn(px + 504, ty, 48, 24, "Prop", false, false, mypc.show_props);

    // Column headers + scroll buttons
    int ly = cy + 102;
    gfx_fill_rect(px, ly, pw - 12, 22, t.surface_alt);
    gfx_draw_text(px + 26, ly + 3, "NAME", t.text_muted);
    gfx_draw_text(px + pw - 178, ly + 3, "SIZE", t.text_muted);
    gfx_draw_text(px + pw - 104, ly + 3, "ACL", t.text_muted);

    FsEntryView list[FS_MAX_FILES];
    int count = collect_dir_entries(list, FS_MAX_FILES);
    int max_rows = (ch - 156) / 22;
    if (max_rows < 1) max_rows = 1;
    if (mypc.scroll > count - max_rows) mypc.scroll = count > max_rows ? count - max_rows : 0;
    if (mypc.scroll < 0) mypc.scroll = 0;

    if (count == 0) {
        gfx_draw_text(px + 12, ly + 32, "(Empty folder - enter name above and click +File/+Dir)", t.text_muted);
    }
    for (int r = 0; r < max_rows && mypc.scroll + r < count; r++) {
        int i = mypc.scroll + r;
        int ry = ly + 24 + r * 22;
        bool sel = (i == mypc.selected);
        if (sel) gfx_fill_rect(px, ry, pw - 12, 21, t.accent);
        IconId ic = list[i].f->is_dir ? IconId::Folder
                  : (ends_with_ci(list[i].short_name, ".bmp") ? IconId::ImageViewer : IconId::File);
        gfx_draw_icon(px + 4, ry + 2, 16, ic);
        uint32_t fg = sel ? 0xFFFFFFFF : t.text;
        gfx_draw_text(px + 26, ry + 3, list[i].short_name, fg, (pw - 220) / FONT_W);

        char sz[16]; int sp = 0;
        if (list[i].f->is_dir) ui_fmt_s(sz, sp, 16, "<DIR>");
        else { ui_fmt_u(sz, sp, 16, list[i].f->size); ui_fmt_s(sz, sp, 16, " B"); }
        gfx_draw_text(px + pw - 178, ry + 3, sz, fg);

        char acl[16]; int ap = 0;
        ui_fmt_s(acl, ap, 16, list[i].f->owner_uid == 0 ? "adm:" : "usr:");
        ui_fmt_u(acl, ap, 16, list[i].f->mode >> 4);
        ui_fmt_u(acl, ap, 16, list[i].f->mode & 0xF);
        gfx_draw_text(px + pw - 104, ry + 3, acl, fg);
    }
    ui_scrollbar(px + pw - 10, ly + 24, max_rows * 22, mypc.scroll, max_rows, count);

    if (mypc.show_props && mypc.selected >= 0 && mypc.selected < count) {
        const File* sf = list[mypc.selected].f;
        int bx = cx + cw - 246, by = ly + 26;
        gfx_round_rect(bx, by, 232, 108, 4, t.surface, t.border_focus);
        gfx_draw_text(bx + 10, by + 8, "Properties", t.accent);
        gfx_draw_text(bx + 10, by + 28, list[mypc.selected].short_name, t.text, 25);
        char pbuf[48]; int bp = 0;
        ui_fmt_s(pbuf, bp, 48, "Owner UID: "); ui_fmt_u(pbuf, bp, 48, sf->owner_uid);
        gfx_draw_text(bx + 10, by + 48, pbuf, t.text_muted);
        bp = 0; ui_fmt_s(pbuf, bp, 48, "Size: "); ui_fmt_u(pbuf, bp, 48, sf->size); ui_fmt_s(pbuf, bp, 48, " bytes");
        gfx_draw_text(bx + 10, by + 66, pbuf, t.text_muted);
        gfx_draw_text(bx + 10, by + 84, fs_can_write(sf) ? "Access: Read/Write" : "Access: Read-Only", t.text);
    }

    ui_btn(cx + cw - 68, cy + ch - 26, 26, 20, "^");
    ui_btn(cx + cw - 38, cy + ch - 26, 26, 20, "v");
    gfx_draw_text(px, cy + ch - 22, mypc.status, t.text_muted, (pw - 76) / FONT_W);
}

void click_mypc(int rx, int ry, int cw, int ch) {
    mypc.focus_field = 0;
    // Places sidebar
    for (int i = 0; i < 5; i++) {
        if (ui_in(rx, ry, 12, 68 + i * 28, 106, 24)) {
            shell_copy(mypc.path, sizeof(mypc.path), mypc_places[i][1]);
            mypc.selected = -1;
            mypc.scroll = 0;
            return;
        }
    }
    if (ui_in(rx, ry, cw - 68, ch - 26, 26, 20)) { if (mypc.scroll > 0) mypc.scroll--; return; }
    if (ui_in(rx, ry, cw - 38, ch - 26, 26, 20)) { mypc.scroll++; return; }

    int px = 128, pw = cw - 136;
    if (ui_in(rx, ry, px, 42, 38, 24)) {
        int len = static_cast<int>(strlen(mypc.path));
        int slash = -1;
        for (int i = len - 1; i >= 0; i--) if (mypc.path[i] == '/') { slash = i; break; }
        if (slash >= 0) mypc.path[slash] = '\0'; else mypc.path[0] = '\0';
        mypc.selected = -1; mypc.scroll = 0;
        return;
    }
    if (ui_in(rx, ry, px + pw - 146, 42, 146, 24)) { mypc.focus_field = 1; return; }
    int ty = 72;
    if (ui_in(rx, ry, px, ty, 108, 24)) { mypc.focus_field = 2; return; }

    FsEntryView list[FS_MAX_FILES];
    int count = collect_dir_entries(list, FS_MAX_FILES);
    const File* sel = (mypc.selected >= 0 && mypc.selected < count) ? list[mypc.selected].f : nullptr;

    if (ui_in(rx, ry, px + 112, ty, 52, 24) && mypc.new_name[0]) {
        char full[FS_MAX_NAME + 1]; mypc_join(mypc.new_name, full, sizeof(full));
        FsStatus st = fs_write(full, "", 0);
        shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Created file" : fs_message(st));
        if (st != FsStatus::Ok) desktop_notify("My PC", fs_message(st));
        return;
    }
    if (ui_in(rx, ry, px + 168, ty, 48, 24) && mypc.new_name[0]) {
        char full[FS_MAX_NAME + 1]; mypc_join(mypc.new_name, full, sizeof(full));
        FsStatus st = fs_mkdir(full);
        shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Created folder" : fs_message(st));
        return;
    }
    if (ui_in(rx, ry, px + 220, ty, 44, 24) && sel && !sel->is_dir) {
        shell_copy(mypc.clip_src, sizeof(mypc.clip_src), sel->name);
        mypc.clip_cut = false;
        shell_copy(mypc.status, sizeof(mypc.status), "Copied to clipboard");
        return;
    }
    if (ui_in(rx, ry, px + 268, ty, 38, 24) && sel && !sel->is_dir) {
        shell_copy(mypc.clip_src, sizeof(mypc.clip_src), sel->name);
        mypc.clip_cut = true;
        shell_copy(mypc.status, sizeof(mypc.status), "Cut to clipboard");
        return;
    }
    if (ui_in(rx, ry, px + 310, ty, 50, 24) && mypc.clip_src[0]) {
        const char* base = mypc.clip_src;
        for (const char* p = mypc.clip_src; *p; p++) if (*p == '/') base = p + 1;
        char dst[FS_MAX_NAME + 1]; mypc_join(mypc.new_name[0] ? mypc.new_name : base, dst, sizeof(dst));
        FsStatus st = mypc.clip_cut ? fs_rename(mypc.clip_src, dst) : fs_copy(mypc.clip_src, dst);
        if (st == FsStatus::Ok && mypc.clip_cut) mypc.clip_src[0] = '\0';
        shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Pasted" : fs_message(st));
        return;
    }
    if (ui_in(rx, ry, px + 364, ty, 40, 24) && sel && mypc.new_name[0]) {
        char dst[FS_MAX_NAME + 1]; mypc_join(mypc.new_name, dst, sizeof(dst));
        FsStatus st = fs_rename(sel->name, dst);
        shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Renamed" : fs_message(st));
        return;
    }
    if (ui_in(rx, ry, px + 408, ty, 40, 24) && sel) {
        FsStatus st = sel->is_dir ? fs_rmdir(sel->name) : fs_remove(sel->name);
        shell_copy(mypc.status, sizeof(mypc.status), st == FsStatus::Ok ? "Deleted" : fs_message(st));
        if (st != FsStatus::Ok) desktop_notify("Permission / FS", fs_message(st));
        mypc.selected = -1;
        return;
    }
    if (ui_in(rx, ry, px + 452, ty, 48, 24)) { mypc.sort_by_size = !mypc.sort_by_size; return; }
    if (ui_in(rx, ry, px + 504, ty, 48, 24)) { mypc.show_props = !mypc.show_props; return; }

    int ly = 102 + 24;
    if (ry >= ly && rx >= px) {
        int idx = mypc.scroll + (ry - ly) / 22;
        if (idx >= 0 && idx < count) {
            if (idx == mypc.selected) {
                if (list[idx].f->is_dir) {
                    shell_copy(mypc.path, sizeof(mypc.path), list[idx].f->name);
                    mypc.selected = -1; mypc.scroll = 0;
                } else if (ends_with_ci(list[idx].short_name, ".bmp")) {
                    desktop_open_image_file(list[idx].f->name);
                } else if (ends_with_ci(list[idx].short_name, ".elf")) {
                    int tid = -1;
                    ElfStatus st = elf_exec(list[idx].f->name, &tid);
                    shell_copy(mypc.status, sizeof(mypc.status), st == ElfStatus::Ok ? "Executed ELF" : elf_message(st));
                    desktop_notify("My PC (ELF)", mypc.status);
                } else {
                    desktop_open_editor_file(list[idx].f->name);
                }
            } else {
                mypc.selected = idx;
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
// 3. WEB BROWSER (Multi-tab, Bookmarks, History, Real HTTP/DNS over e1000)
// ============================================================================
struct BrowserTab {
    bool used;
    char url[96];
    char body[1024];
    char status[80];
    char hist[6][96];
    int hist_len, hist_pos;
    int scroll_row;
};

struct BrowserState {
    BrowserTab tabs[4];
    int active;
    char url_edit[96];
    bool url_focused;
    bool show_bookmarks;
    bool show_history;
} br = {};

void browser_load(BrowserTab& tab, const char* raw, bool push_hist) {
    char target[96];
    shell_copy(target, sizeof(target), raw);
    if (!target[0]) return;
    tab.scroll_row = 0;
    if (strcmp(target, "about:home") == 0) {
        shell_copy(tab.url, sizeof(tab.url), "about:home");
        shell_copy(br.url_edit, sizeof(br.url_edit), "about:home");
        shell_copy(tab.status, sizeof(tab.status), "Local Start Page");
        return;
    }
    bool has_dot = false, has_proto = (memcmp(target, "http://", 7) == 0 || memcmp(target, "https://", 8) == 0);
    for (int i = 0; target[i]; i++) if (target[i] == '.') has_dot = true;
    if (!has_proto && !has_dot) {
        char q[96]; int qp = 0;
        ui_fmt_s(q, qp, 96, "http://www.google.com/search?q=");
        for (int i = 0; target[i] && qp < 94; i++) q[qp++] = (target[i] == ' ') ? '+' : target[i];
        q[qp] = '\0';
        shell_copy(target, sizeof(target), q);
    } else if (!has_proto) {
        char u[96]; int up = 0;
        ui_fmt_s(u, up, 96, "http://"); ui_fmt_s(u, up, 96, target);
        shell_copy(target, sizeof(target), u);
    }

    shell_copy(tab.url, sizeof(tab.url), target);
    shell_copy(br.url_edit, sizeof(br.url_edit), target);
    if (push_hist && tab.hist_len < 6) {
        tab.hist_pos = tab.hist_len;
        shell_copy(tab.hist[tab.hist_len++], 96, target);
    }
    fs_append("browser_hist.txt", target, strlen(target));
    fs_append("browser_hist.txt", "\n", 1);

    int rlen = 0;
    HttpStatus st = net_http_get(target, tab.body, sizeof(tab.body), &rlen);
    shell_copy(tab.status, sizeof(tab.status), net_http_message(st));
    if (st != HttpStatus::Ok) {
        int bp = 0;
        ui_fmt_s(tab.body, bp, sizeof(tab.body), "Unable to load URL: ");
        ui_fmt_s(tab.body, bp, sizeof(tab.body), target);
        ui_fmt_s(tab.body, bp, sizeof(tab.body), "\nReason: ");
        ui_fmt_s(tab.body, bp, sizeof(tab.body), net_http_message(st));
        ui_fmt_s(tab.body, bp, sizeof(tab.body), "\n\nTip: Try http://example.com or http://info.cern.ch over QEMU e1000 SLIRP.");
    }
}

void draw_browser(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    int tx = cx + 8;
    for (int i = 0; i < 4; i++) {
        if (!br.tabs[i].used) continue;
        char lbl[16]; int lp = 0;
        ui_fmt_s(lbl, lp, 16, "Tab "); ui_fmt_u(lbl, lp, 16, static_cast<uint32_t>(i + 1));
        ui_btn(tx, cy + 6, 76, 24, lbl, i == br.active);
        tx += 80;
    }
    ui_btn(tx, cy + 6, 28, 24, "+");
    ui_btn(cx + cw - 110, cy + 6, 70, 24, "Home");
    ui_btn(cx + cw - 36, cy + 6, 28, 24, "x", false, true);

    int ny = cy + 36;
    ui_btn(cx + 8, ny, 34, 24, "<");
    ui_btn(cx + 46, ny, 34, 24, ">");
    ui_btn(cx + 84, ny, 44, 24, "Rel");
    ui_box(cx + 132, ny, cw - 344, 24, br.url_edit, br.url_focused);
    ui_btn(cx + cw - 206, ny, 40, 24, "Go", true);
    ui_btn(cx + cw - 162, ny, 36, 24, "BM");
    ui_btn(cx + cw - 122, ny, 56, 24, "Save");
    ui_btn(cx + cw - 62, ny, 54, 24, "Hist", false, false, br.show_history);

    BrowserTab& tab = br.tabs[br.active];
    gfx_round_rect(cx + 8, cy + 68, cw - 24, ch - 100, 3, t.surface_alt, t.border);
    if (!br.show_history && !br.show_bookmarks && strcmp(tab.url, "about:home") == 0) {
        gfx_draw_text_2x(cx + 24, cy + 88, "TriOS Web Browser", t.accent);
        gfx_draw_text(cx + 24, cy + 128, "Real IPv4 + DNS + TCP HTTP/1.x client over Intel e1000", t.text);
        NetStats ns = net_stats();
        char ninfo[72]; int np = 0;
        ui_fmt_s(ninfo, np, 72, "NIC: "); ui_fmt_s(ninfo, np, 72, ns.link_up ? "Online" : "Offline");
        ui_fmt_s(ninfo, np, 72, "   IP: ");
        char ip[16]; net_format_ipv4(ns.ip, ip, sizeof(ip));
        ui_fmt_s(ninfo, np, 72, ip);
        gfx_draw_text(cx + 24, cy + 152, ninfo, t.text_muted);
        gfx_draw_text(cx + 24, cy + 188, "Quick Links:", t.text);
        ui_btn(cx + 24, cy + 210, 170, 28, "example.com", true);
        ui_btn(cx + 202, cy + 210, 170, 28, "info.cern.ch");
        ui_btn(cx + 380, cy + 210, 170, 28, "10.0.2.2 (Host)");
        gfx_draw_text(cx + 24, cy + 258, "Security Note: HTTPS/TLS requires mbedTLS + CSPRNG (plaintext HTTP active).", t.warning);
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
        int max_rows = (ch - 114) / 16;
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
        ui_scrollbar(cx + cw - 14, cy + 68, ch - 100, tab.scroll_row, max_rows, row);
    }

    ui_btn(cx + 8, cy + ch - 26, 86, 20, "Bookmarks", false, false, br.show_bookmarks);
    ui_btn(cx + 98, cy + ch - 26, 94, 20, "Clear Data");
    ui_btn(cx + cw - 62, cy + ch - 26, 24, 20, "^");
    ui_btn(cx + cw - 34, cy + ch - 26, 24, 20, "v");
    bool is_https = (memcmp(tab.url, "https://", 8) == 0);
    bool is_local = (strcmp(tab.url, "about:home") == 0);
    gfx_draw_text(cx + 202, cy + ch - 24, is_local ? "[LOCAL]" : (is_https ? "[HTTPS N/A]" : "[HTTP]"),
                  is_local ? t.success : (is_https ? t.danger : t.warning));
    gfx_draw_text(cx + 292, cy + ch - 24, tab.status, t.text_muted, (cw - 364) / FONT_W);
}

void click_browser(int rx, int ry, int cw, int ch) {
    br.url_focused = false;
    int tx = 8;
    for (int i = 0; i < 4; i++) {
        if (!br.tabs[i].used) continue;
        if (ui_in(rx, ry, tx, 6, 76, 24)) {
            br.active = i;
            shell_copy(br.url_edit, sizeof(br.url_edit), br.tabs[i].url);
            return;
        }
        tx += 80;
    }
    if (ui_in(rx, ry, tx, 6, 28, 24)) {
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
        if (ui_in(rx, ry, 24, 210, 170, 28)) { browser_load(tab, "http://example.com", true); return; }
        if (ui_in(rx, ry, 202, 210, 170, 28)) { browser_load(tab, "http://info.cern.ch", true); return; }
        if (ui_in(rx, ry, 380, 210, 170, 28)) { browser_load(tab, "http://10.0.2.2", true); return; }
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
    shell_copy(mypc.status, sizeof(mypc.status), "Double-click folder/file to open");
    mypc.selected = -1;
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
    shell_copy(mypc.path, sizeof(mypc.path), path ? path : "");
    mypc.selected = -1;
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
            return mypc.selected >= 0 && mypc.selected < count ? list[mypc.selected].f->name : nullptr;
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
