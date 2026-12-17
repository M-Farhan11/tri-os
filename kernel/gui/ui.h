// Shared lightweight immediate-mode UI helpers for native TriOS apps.
#pragma once
#include <stdint.h>
#include "asmlib.h"
#include "gfx.h"

inline int ui_cursor_x = -1;
inline int ui_cursor_y = -1;

inline void ui_set_cursor(int x, int y) { ui_cursor_x = x; ui_cursor_y = y; }

inline bool ui_in(int px, int py, int x, int y, int w, int h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}

inline void ui_btn(int x, int y, int w, int h, const char* label,
                   bool primary = false, bool danger = false, bool active = false) {
    const Theme& t = gfx_theme();
    bool hov = ui_in(ui_cursor_x, ui_cursor_y, x, y, w, h);
    uint32_t bg = primary ? t.accent : (danger ? t.danger : ((active || hov) ? t.surface_hover : t.surface_alt));
    uint32_t fg = (primary || danger) ? 0xFFFFFFFF : t.text;
    uint32_t bd = (primary || danger) ? (hov ? t.text : bg) : ((active || hov) ? t.border_focus : t.border);
    gfx_round_rect(x, y, w, h, 3, bg, bd);
    int tw = gfx_text_width(label);
    int tx = x + (w - tw) / 2;
    if (tx < x + 4) tx = x + 4;
    gfx_draw_text(tx, y + (h - FONT_H) / 2, label, fg, (w - 8) / FONT_W);
}

inline void ui_scrollbar(int x, int y, int h, int offset, int visible, int total) {
    if (total <= visible || h < 20 || visible <= 0) return;
    const Theme& t = gfx_theme();
    gfx_round_rect(x, y, 8, h, 2, t.surface_alt, t.border);
    int th = (h * visible) / total;
    if (th < 14) th = 14;
    int max_off = total - visible;
    int ty = y + ((h - th) * (offset > max_off ? max_off : offset)) / max_off;
    gfx_round_rect(x + 1, ty + 1, 6, th - 2, 2, t.accent, 0);
}

inline void ui_box(int x, int y, int w, int h, const char* text, bool focused,
                   bool masked = false, const char* placeholder = nullptr) {
    const Theme& t = gfx_theme();
    gfx_round_rect(x, y, w, h, 3, t.surface_alt, focused ? t.border_focus : t.border);
    char disp[64];
    int n = 0;
    int max_c = (w - 14) / FONT_W;
    if (max_c > 63) max_c = 63;
    if (text && text[0]) {
        int len = static_cast<int>(strlen(text));
        int start = len > max_c ? len - max_c : 0;
        for (int i = start; text[i] && n < 63; i++) disp[n++] = masked ? '*' : text[i];
        disp[n] = '\0';
        gfx_draw_text(x + 6, y + (h - FONT_H) / 2, disp, t.text);
    } else if (placeholder && !focused) {
        gfx_draw_text(x + 6, y + (h - FONT_H) / 2, placeholder, t.text_muted, max_c);
    }
    if (focused) {
        gfx_fill_rect(x + 6 + n * FONT_W, y + 5, 2, h - 10, t.accent);
    }
}

inline void ui_nav_item(int x, int y, int w, int h, IconId icon, const char* label, bool active) {
    const Theme& t = gfx_theme();
    bool hov = ui_in(ui_cursor_x, ui_cursor_y, x, y, w, h);
    if (active || hov) gfx_round_rect(x, y, w, h, 3, active ? t.surface_hover : t.surface_alt, 0);
    if (active) gfx_fill_rect(x + 2, y + 6, 3, h - 12, t.accent);
    gfx_draw_icon(x + 10, y + (h - 16) / 2, 16, icon);
    gfx_draw_text(x + 32, y + (h - FONT_H) / 2, label, active ? t.text : t.text_muted, (w - 36) / FONT_W);
}

inline void ui_toggle(int x, int y, bool on) {
    const Theme& t = gfx_theme();
    gfx_round_rect(x, y, 36, 18, 3, on ? t.accent : t.surface_alt, on ? t.accent : t.text_muted);
    gfx_round_rect(on ? x + 20 : x + 3, y + 3, 12, 12, 2, 0xFFFFFFFF, 0);
}

inline void ui_bar(int x, int y, int w, int h, int pct, uint32_t fill) {
    const Theme& t = gfx_theme();
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    gfx_round_rect(x, y, w, h, 2, t.surface_alt, t.border);
    int fw = ((w - 2) * pct) / 100;
    if (fw > 0) gfx_fill_rect(x + 1, y + 1, fw, h - 2, fill);
}

inline void ui_fmt_u(char* buf, int& pos, int cap, uint32_t val) {
    char tmp[12];
    int n = 0;
    do { tmp[n++] = static_cast<char>('0' + val % 10); val /= 10; } while (val && n < 12);
    while (n > 0 && pos < cap - 1) buf[pos++] = tmp[--n];
    buf[pos] = '\0';
}

inline void ui_fmt_s(char* buf, int& pos, int cap, const char* s) {
    while (s && *s && pos < cap - 1) buf[pos++] = *s++;
    buf[pos] = '\0';
}

inline bool ui_contains_ci(const char* hay, const char* needle);

// Index of the tab whose name starts with `want` (case-insensitive, so "date" finds "Date & Time"), or -1.
inline int ui_tab_lookup(const char* const* names, int n, const char* want) {
    if (!want || !*want) return -1;
    for (int i = 0; i < n; i++) {
        int j = 0;
        while (want[j]) {
            char a = names[i][j], b = want[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            j++;
        }
        if (!want[j]) return i;
    }
    return -1;
}

inline bool ui_contains_ci(const char* hay, const char* needle) {
    if (!needle || !*needle) return true;
    if (!hay) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j]) {
            char a = hay[i + j], b = needle[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            j++;
        }
        if (!needle[j]) return true;
    }
    return false;
}

inline bool ui_type_char(char* buf, int cap, int key) {
    int len = static_cast<int>(strlen(buf));
    if (key == '\b') {
        if (len > 0) { buf[len - 1] = '\0'; return true; }
        return false;
    }
    if (key >= ' ' && key < 0x7F && len < cap - 1) {
        buf[len] = static_cast<char>(key);
        buf[len + 1] = '\0';
        return true;
    }
    return false;
}
