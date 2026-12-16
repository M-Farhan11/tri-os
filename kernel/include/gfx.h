// 2D graphics engine, bitmap typography, icon rasterizer, and Light/Dark theme tokens.
#pragma once
#include <stdint.h>

constexpr int FONT_W = 8;
constexpr int FONT_H = 16;

struct Theme {
    bool dark;
    uint32_t bg_top, bg_bottom;
    uint32_t surface, surface_alt, surface_hover;
    uint32_t border, border_focus;
    uint32_t text, text_muted;
    uint32_t accent, accent_text;
    uint32_t taskbar, taskbar_border;
    uint32_t title_active, title_inactive;
    uint32_t danger, success, warning;
};

enum class IconId {
    Folder, File, MyPC, Terminal, Browser, Settings,
    TaskMgr, Security, AppMgr, Editor, Calc, Recovery,
    ImageViewer, Screenshot, Lock, Search, Bell, Net, Audio, Power, User, Assistant, Diagnostics
};

const Theme& gfx_theme();
void gfx_set_dark(bool dark);
void gfx_set_accent(uint32_t color);
void gfx_set_wallpaper(int preset);  // 0..3
int gfx_wallpaper();

void gfx_put_pixel(int x, int y, uint32_t color);
void gfx_fill_rect(int x, int y, int w, int h, uint32_t color);
void gfx_alpha_rect(int x, int y, int w, int h, uint32_t color, uint8_t alpha);
void gfx_stroke_rect(int x, int y, int w, int h, uint32_t color);
void gfx_round_rect(int x, int y, int w, int h, int r, uint32_t fill, uint32_t border);
void gfx_shadow_rect(int x, int y, int w, int h);
void gfx_draw_wallpaper();

void gfx_draw_char(int x, int y, char c, uint32_t fg, int scale = 1);
void gfx_draw_text(int x, int y, const char* text, uint32_t fg, int max_chars = 0);
void gfx_draw_text_2x(int x, int y, const char* text, uint32_t fg);
int gfx_text_width(const char* text);

void gfx_draw_icon(int x, int y, int size, IconId id);
void gfx_draw_cursor(int x, int y);
void gfx_set_clip(int x, int y, int w, int h);
void gfx_reset_clip();
