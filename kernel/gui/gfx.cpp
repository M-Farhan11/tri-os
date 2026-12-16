#include "gfx.h"
#include "asmlib.h"
#include "fb.h"

const uint8_t* font_glyph8x8(char c);

namespace {
Theme dark_theme = {
    true,
    0xFF0A1428, 0xFF112A46,  // Windows 11 Bloom dark navy gradient
    0xFF202020, 0xFF2B2B2B, 0xFF383838,
    0xFF3A3A3A, 0xFF0078D4,
    0xFFF3F3F3, 0xFFA6A6A6,
    0xFF0078D4, 0xFFFFFFFF,
    0xFF1C1C1C, 0xFF303030,
    0xFF1F1F1F, 0xFF171717,
    0xFFEF4444, 0xFF22C55E, 0xFFF59E0B,
};

Theme light_theme = {
    false,
    0xFFDBEAFE, 0xFF93C5FD,
    0xFFF8FAFC, 0xFFE2E8F0, 0xFFCBD5E1,
    0xFFCBD5E1, 0xFF2563EB,
    0xFF0F172A, 0xFF475569,
    0xFF2563EB, 0xFFFFFFFF,
    0xFFE2E8F0, 0xFFCBD5E1,
    0xFFF1F5F9, 0xFFE2E8F0,
    0xFFDC2626, 0xFF16A34A, 0xFFD97706,
};

bool is_dark = true;
int wallpaper_preset = 0;
int clip_x0 = 0, clip_y0 = 0, clip_x1 = 1024, clip_y1 = 768;

inline uint32_t blend_pixel(uint32_t dst, uint32_t src, uint8_t a) {
    uint32_t rb = (((src & 0xFF00FFu) * a) + ((dst & 0xFF00FFu) * (255u - a))) >> 8;
    uint32_t g  = (((src & 0x00FF00u) * a) + ((dst & 0x00FF00u) * (255u - a))) >> 8;
    return 0xFF000000u | (rb & 0xFF00FFu) | (g & 0x00FF00u);
}
}  // namespace

const Theme& gfx_theme() { return is_dark ? dark_theme : light_theme; }
void gfx_set_dark(bool dark) { is_dark = dark; }
void gfx_set_accent(uint32_t color) {
    dark_theme.accent = color; dark_theme.border_focus = color;
    light_theme.accent = color; light_theme.border_focus = color;
}
void gfx_set_wallpaper(int preset) { wallpaper_preset = (preset >= 0 && preset <= 3) ? preset : 0; }
int gfx_wallpaper() { return wallpaper_preset; }

void gfx_set_clip(int x, int y, int w, int h) {
    clip_x0 = x < 0 ? 0 : x;
    clip_y0 = y < 0 ? 0 : y;
    clip_x1 = x + w > fb_width() ? fb_width() : x + w;
    clip_y1 = y + h > fb_height() ? fb_height() : y + h;
}

void gfx_reset_clip() {
    clip_x0 = 0;
    clip_y0 = 0;
    clip_x1 = fb_width();
    clip_y1 = fb_height();
}

void gfx_put_pixel(int x, int y, uint32_t color) {
    if (x < clip_x0 || y < clip_y0 || x >= clip_x1 || y >= clip_y1) return;
    fb_backbuffer()[y * fb_width() + x] = color;
}

void gfx_fill_rect(int x, int y, int w, int h, uint32_t color) {
    int x0 = x < clip_x0 ? clip_x0 : x;
    int y0 = y < clip_y0 ? clip_y0 : y;
    int x1 = x + w > clip_x1 ? clip_x1 : x + w;
    int y1 = y + h > clip_y1 ? clip_y1 : y + h;
    if (x0 >= x1 || y0 >= y1) return;
    uint32_t* buf = fb_backbuffer();
    int stride = fb_width();
    uint32_t count = static_cast<uint32_t>(x1 - x0);
    for (int row = y0; row < y1; row++) {
        fast_fill_rect32(buf + row * stride + x0, color, count);
    }
}

void gfx_alpha_rect(int x, int y, int w, int h, uint32_t color, uint8_t alpha) {
    int x0 = x < clip_x0 ? clip_x0 : x;
    int y0 = y < clip_y0 ? clip_y0 : y;
    int x1 = x + w > clip_x1 ? clip_x1 : x + w;
    int y1 = y + h > clip_y1 ? clip_y1 : y + h;
    if (x0 >= x1 || y0 >= y1) return;
    uint32_t* buf = fb_backbuffer();
    int stride = fb_width();
    for (int row = y0; row < y1; row++) {
        uint32_t* p = buf + row * stride + x0;
        for (int col = x0; col < x1; col++) {
            *p = blend_pixel(*p, color, alpha);
            p++;
        }
    }
}

void gfx_stroke_rect(int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    gfx_fill_rect(x, y, w, 1, color);
    gfx_fill_rect(x, y + h - 1, w, 1, color);
    gfx_fill_rect(x, y, 1, h, color);
    gfx_fill_rect(x + w - 1, y, 1, h, color);
}

void gfx_round_rect(int x, int y, int w, int h, int r, uint32_t fill, uint32_t border) {
    if (w <= 2 || h <= 2) return;
    if (r <= 1) {
        gfx_fill_rect(x, y, w, h, fill);
        if (border) gfx_stroke_rect(x, y, w, h, border);
        return;
    }
    gfx_fill_rect(x + 1, y + 1, w - 2, h - 2, fill);
    if (border) {
        gfx_fill_rect(x + 2, y, w - 4, 1, border);
        gfx_fill_rect(x + 2, y + h - 1, w - 4, 1, border);
        gfx_fill_rect(x, y + 2, 1, h - 4, border);
        gfx_fill_rect(x + w - 1, y + 2, 1, h - 4, border);
        gfx_put_pixel(x + 1, y + 1, border);
        gfx_put_pixel(x + w - 2, y + 1, border);
        gfx_put_pixel(x + 1, y + h - 2, border);
        gfx_put_pixel(x + w - 2, y + h - 2, border);
    }
}

void gfx_shadow_rect(int x, int y, int w, int h) {
    gfx_alpha_rect(x + 4, y + 4, w, h, 0xFF000000, 55);
    gfx_alpha_rect(x + 2, y + 2, w, h, 0xFF000000, 45);
}

void gfx_draw_wallpaper() {
    int w = fb_width(), h = fb_height();
    uint32_t* buf = fb_backbuffer();
    uint32_t c0 = 0xFF0B132B, c1 = 0xFF1C2541;
    if (wallpaper_preset == 1) { c0 = 0xFF0F2027; c1 = 0xFF2C5364; }
    else if (wallpaper_preset == 2) { c0 = 0xFF1E293B; c1 = 0xFF312E81; }
    else if (wallpaper_preset == 3) { c0 = 0xFF2C001E; c1 = 0xFF772953; }  // Ubuntu aubergine
    if (!is_dark && wallpaper_preset == 0) { c0 = 0xFFBAE6FD; c1 = 0xFF60A5FA; }

    int r0 = (c0 >> 16) & 0xFF, g0 = (c0 >> 8) & 0xFF, b0 = c0 & 0xFF;
    int r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
    for (int y = 0; y < h; y++) {
        uint8_t r = static_cast<uint8_t>(r0 + ((r1 - r0) * y) / h);
        uint8_t g = static_cast<uint8_t>(g0 + ((g1 - g0) * y) / h);
        uint8_t b = static_cast<uint8_t>(b0 + ((b1 - b0) * y) / h);
        uint32_t col = 0xFF000000u | (r << 16) | (g << 8) | b;
        fast_fill_rect32(buf + y * w, col, static_cast<uint32_t>(w));
    }

    // Crisp geometric accent bands (clean modern desktop aesthetic).
    gfx_alpha_rect(w - 420, 40, 360, 360, gfx_theme().accent, 28);
    gfx_alpha_rect(w - 280, 180, 240, 240, 0xFF38BDF8, 22);
}

void gfx_draw_char(int x, int y, char c, uint32_t fg, int scale) {
    const uint8_t* g = font_glyph8x8(c);
    for (int row = 0; row < 8; row++) {
        uint8_t bits = g[row];
        for (int col = 0; col < 8; col++) {
            if (!(bits & (0x80u >> col))) continue;
            if (scale == 1) {
                gfx_put_pixel(x + col, y + row * 2, fg);
                gfx_put_pixel(x + col, y + row * 2 + 1, fg);
            } else {
                gfx_fill_rect(x + col * scale, y + row * 2 * scale, scale, 2 * scale, fg);
            }
        }
    }
}

void gfx_draw_text(int x, int y, const char* text, uint32_t fg, int max_chars) {
    if (!text) return;
    int cx = x;
    for (int i = 0; text[i]; i++) {
        if (max_chars > 0 && i >= max_chars) break;
        gfx_draw_char(cx, y, text[i], fg, 1);
        cx += FONT_W;
    }
}

void gfx_draw_text_2x(int x, int y, const char* text, uint32_t fg) {
    if (!text) return;
    int cx = x;
    for (int i = 0; text[i]; i++) {
        gfx_draw_char(cx, y, text[i], fg, 2);
        cx += FONT_W * 2;
    }
}

int gfx_text_width(const char* text) {
    return text ? static_cast<int>(strlen(text)) * FONT_W : 0;
}

void gfx_draw_icon(int x, int y, int size, IconId id) {
    const Theme& t = gfx_theme();
    int s = size;
    switch (id) {
        case IconId::Folder:
            gfx_round_rect(x + 2, y + 3, s / 2, 4, 1, 0xFFF59E0B, 0xFFD97706);
            gfx_round_rect(x + 2, y + 6, s - 4, s - 9, 2, 0xFFFBBF24, 0xFFD97706);
            break;
        case IconId::File:
            gfx_round_rect(x + 4, y + 2, s - 8, s - 4, 2, 0xFFF8FAFC, 0xFF64748B);
            gfx_fill_rect(x + 7, y + 7, s - 14, 2, 0xFF94A3B8);
            gfx_fill_rect(x + 7, y + 11, s - 14, 2, 0xFF94A3B8);
            break;
        case IconId::MyPC:
            gfx_round_rect(x + 2, y + 3, s - 4, s - 9, 2, 0xFF3B82F6, 0xFF1D4ED8);
            gfx_fill_rect(x + 5, y + 6, s - 10, s - 15, 0xFF93C5FD);
            gfx_fill_rect(x + s / 2 - 4, y + s - 6, 8, 3, 0xFF94A3B8);
            break;
        case IconId::Terminal:
            gfx_round_rect(x + 2, y + 3, s - 4, s - 6, 2, 0xFF0F172A, 0xFF475569);
            gfx_fill_rect(x + 6, y + 9, 5, 2, 0xFF22C55E);
            gfx_fill_rect(x + 13, y + 13, 6, 2, 0xFFF8FAFC);
            break;
        case IconId::Browser:
            gfx_round_rect(x + 2, y + 2, s - 4, s - 4, 4, 0xFF0284C7, 0xFF0369A1);
            gfx_stroke_rect(x + 6, y + 6, s - 12, s - 12, 0xFFE0F2FE);
            gfx_fill_rect(x + 4, y + s / 2 - 1, s - 8, 2, 0xFFE0F2FE);
            break;
        case IconId::Settings:
            gfx_round_rect(x + 3, y + 3, s - 6, s - 6, 3, 0xFF64748B, 0xFF475569);
            gfx_round_rect(x + s / 2 - 4, y + s / 2 - 4, 8, 8, 2, t.surface, 0xFF94A3B8);
            break;
        case IconId::TaskMgr:
            gfx_round_rect(x + 2, y + 3, s - 4, s - 6, 2, 0xFF1E293B, 0xFF22C55E);
            gfx_fill_rect(x + 5, y + s - 9, 4, 4, 0xFF22C55E);
            gfx_fill_rect(x + 11, y + s - 13, 4, 8, 0xFF3B82F6);
            gfx_fill_rect(x + 17, y + s - 11, 4, 6, 0xFFF59E0B);
            break;
        case IconId::Security:
            gfx_round_rect(x + 4, y + 2, s - 8, s - 4, 3, 0xFF16A34A, 0xFF15803D);
            gfx_fill_rect(x + s / 2 - 2, y + 6, 4, s - 12, 0xFFFFFFFF);
            gfx_fill_rect(x + 8, y + s / 2 - 2, s - 16, 4, 0xFFFFFFFF);
            break;
        case IconId::AppMgr:
            gfx_round_rect(x + 2, y + 2, s / 2 - 3, s / 2 - 3, 1, 0xFF3B82F6, 0);
            gfx_round_rect(x + s / 2 + 1, y + 2, s / 2 - 3, s / 2 - 3, 1, 0xFF22C55E, 0);
            gfx_round_rect(x + 2, y + s / 2 + 1, s / 2 - 3, s / 2 - 3, 1, 0xFFF59E0B, 0);
            gfx_round_rect(x + s / 2 + 1, y + s / 2 + 1, s / 2 - 3, s / 2 - 3, 1, 0xFFA855F7, 0);
            break;
        case IconId::Editor:
            gfx_round_rect(x + 4, y + 2, s - 8, s - 4, 2, 0xFFFDE68A, 0xFFD97706);
            gfx_fill_rect(x + 7, y + 7, s - 14, 2, 0xFF78350F);
            gfx_fill_rect(x + 7, y + 11, s - 14, 2, 0xFF78350F);
            break;
        case IconId::Calc:
            gfx_round_rect(x + 4, y + 2, s - 8, s - 4, 2, 0xFF334155, 0xFF475569);
            gfx_fill_rect(x + 7, y + 5, s - 14, 4, 0xFF38BDF8);
            gfx_fill_rect(x + 7, y + 12, 4, 4, 0xFFF8FAFC);
            gfx_fill_rect(x + 13, y + 12, 4, 4, 0xFFF59E0B);
            break;
        case IconId::Recovery:
            gfx_round_rect(x + 2, y + 2, s - 4, s - 4, 3, 0xFFDC2626, 0xFF991B1B);
            gfx_fill_rect(x + s / 2 - 2, y + 6, 4, s - 12, 0xFFFFFFFF);
            gfx_fill_rect(x + 6, y + s / 2 - 2, s - 12, 4, 0xFFFFFFFF);
            break;
        case IconId::ImageViewer:
            gfx_round_rect(x + 2, y + 3, s - 4, s - 6, 2, 0xFF0EA5E9, 0xFF0284C7);
            gfx_fill_rect(x + s - 10, y + 6, 4, 4, 0xFFFDE047);
            gfx_fill_rect(x + 5, y + s - 9, s / 2 - 3, 4, 0xFF10B981);
            gfx_fill_rect(x + s / 2, y + s - 11, s / 2 - 5, 6, 0xFF059669);
            break;
        case IconId::Screenshot:
            gfx_round_rect(x + 2, y + 5, s - 4, s - 8, 2, 0xFF475569, 0xFF334155);
            gfx_fill_rect(x + s / 2 - 4, y + 2, 8, 3, 0xFF64748B);
            gfx_round_rect(x + s / 2 - 4, y + s / 2 - 2, 8, 8, 2, 0xFF38BDF8, 0xFFFFFFFF);
            break;
        case IconId::Lock:
            gfx_stroke_rect(x + s / 2 - 4, y + 2, 8, 6, t.text);
            gfx_round_rect(x + 3, y + 7, s - 6, s - 9, 2, 0xFFF59E0B, 0xFFD97706);
            break;
        case IconId::Search:
            gfx_stroke_rect(x + 2, y + 2, 9, 9, t.text);
            gfx_fill_rect(x + 10, y + 10, 4, 2, t.text);
            break;
        case IconId::Bell:
            gfx_fill_rect(x + s / 2 - 2, y + 2, 4, 2, t.text);
            gfx_round_rect(x + 4, y + 4, s - 8, s - 9, 2, t.text, 0);
            gfx_fill_rect(x + 2, y + s - 6, s - 4, 2, t.text);
            gfx_fill_rect(x + s / 2 - 1, y + s - 3, 2, 2, t.accent);
            break;
        case IconId::Net:
            gfx_fill_rect(x + 2, y + s - 5, 3, 3, t.accent);
            gfx_fill_rect(x + 7, y + s - 8, 3, 6, t.accent);
            gfx_fill_rect(x + 12, y + s - 11, 3, 9, t.accent);
            break;
        case IconId::Audio:
            gfx_fill_rect(x + 3, y + 5, 4, 6, t.text);
            gfx_fill_rect(x + 7, y + 3, 3, 10, t.text);
            gfx_fill_rect(x + 12, y + 5, 2, 6, t.accent);
            break;
        case IconId::Power:
            gfx_stroke_rect(x + 3, y + 3, s - 6, s - 6, t.danger);
            gfx_fill_rect(x + s / 2 - 1, y + 1, 2, 7, t.danger);
            break;
        case IconId::User: {
            int hs = s / 3;
            gfx_round_rect(x + (s - hs) / 2, y + 2, hs, hs, 3, t.accent, 0);
            gfx_round_rect(x + 3, y + hs + 4, s - 6, s - hs - 6, 3, t.accent, 0);
            break;
        }
        case IconId::Diagnostics:  // pulse line on a monitor
            gfx_round_rect(x + 1, y + 3, s - 2, s - 8, 2, 0xFF0F172A, 0xFF475569);
            gfx_fill_rect(x + 4, y + s / 2, s / 4, 2, 0xFF22C55E);
            gfx_fill_rect(x + 4 + s / 4, y + 6, 2, s / 2 - 4, 0xFF22C55E);
            gfx_fill_rect(x + 6 + s / 4, y + s / 2, s / 2 - 8, 2, 0xFF22C55E);
            gfx_fill_rect(x + s / 2 - 1, y + s - 5, 2, 3, 0xFF475569);
            break;
        case IconId::Assistant: {  // microphone capsule on a stand: Alex voice agent
            int mw = s / 3 + 1, mh = s / 2 + 1;
            gfx_round_rect(x + (s - mw) / 2, y + 1, mw, mh, mw / 2, t.accent, 0);
            gfx_stroke_rect(x + s / 4, y + mh / 2 + 1, s / 2, mh / 2 + 2, t.text);
            gfx_fill_rect(x + s / 2 - 1, y + mh + 3, 2, s - mh - 6, t.text);
            gfx_fill_rect(x + s / 3, y + s - 3, s / 3, 2, t.text);
            break;
        }
    }
}

void gfx_draw_cursor(int x, int y) {
    static const uint8_t shape[14] = {
        0x80, 0xC0, 0xE0, 0xF0, 0xF8, 0xFC, 0xFE,
        0xFF, 0xF8, 0xD8, 0x8C, 0x0C, 0x06, 0x00
    };
    for (int row = 0; row < 14; row++) {
        for (int col = 0; col < 8; col++) {
            if (shape[row] & (0x80u >> col)) {
                gfx_put_pixel(x + col - 1, y + row, 0xFF000000);
                gfx_put_pixel(x + col + 1, y + row, 0xFF000000);
                gfx_put_pixel(x + col, y + row + 1, 0xFF000000);
                gfx_put_pixel(x + col, y + row, 0xFFFFFFFF);
            }
        }
    }
}
