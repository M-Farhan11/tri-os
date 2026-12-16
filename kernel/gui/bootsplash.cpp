// Graphical boot screen: TriOS mark + progress bar (Windows-style) over a live list of the kernel's
// real init stages with [ OK ] / [FAIL] results (Linux-style). Nothing here is timed or faked:
// each line appears when kernel_main() actually starts that stage and resolves when it returns.
#include "desktop.h"
#include "fb.h"
#include "shell.h"
#include "ui.h"
#include "version.h"

namespace {
constexpr int MAX_STEPS = 12;
constexpr int TOTAL_STEPS = 10;  // stages kernel_main() reports; drives the progress bar

struct Step {
    char label[48];
    int state;  // 0 running, 1 ok, 2 failed
};

bool active = false;
Step steps[MAX_STEPS];
int count = 0;

void draw_mark(int x, int y, int s) {
    const Theme& t = gfx_theme();
    int h = s / 2 - 3;
    gfx_round_rect(x, y, h, h, 4, t.accent, 0);
    gfx_round_rect(x + h + 6, y, h, h, 4, t.success, 0);
    gfx_round_rect(x, y + h + 6, h, h, 4, t.warning, 0);
    gfx_round_rect(x + h + 6, y + h + 6, h, h, 4, t.danger, 0);
}

void render() {
    const Theme& t = gfx_theme();
    int w = fb_width(), h = fb_height();
    // Calm vertical gradient between the theme's desktop tokens (no wallpaper bands while booting).
    for (int y = 0; y < h; y++) {
        uint32_t c = 0xFF000000u;
        for (int sh = 0; sh <= 16; sh += 8) {
            int a = (t.bg_top >> sh) & 0xFF, b = (t.bg_bottom >> sh) & 0xFF;
            c |= static_cast<uint32_t>(a + (b - a) * y / h) << sh;
        }
        gfx_fill_rect(0, y, w, 1, c);
    }

    draw_mark(w / 2 - 36, 150, 72);
    gfx_draw_text_2x(w / 2 - gfx_text_width("TriOS"), 246, "TriOS", t.text);
    const char* sub = "Version " TRIOS_VERSION "  |  32-bit x86 Desktop OS";
    gfx_draw_text(w / 2 - gfx_text_width(sub) / 2, 288, sub, t.text_muted);

    int done = 0;
    for (int i = 0; i < count; i++) if (steps[i].state != 0) done++;
    int pct = done * 100 / TOTAL_STEPS;
    ui_bar(w / 2 - 160, 324, 320, 6, pct > 100 ? 100 : pct, t.accent);

    // Stage log, newest last, in a fixed column so lines never jump.
    int x = w / 2 - 200, y = 360;
    for (int i = 0; i < count; i++) {
        const Step& s = steps[i];
        const char* tag = s.state == 1 ? "[  OK  ]" : s.state == 2 ? "[ FAIL ]" : "[  ..  ]";
        uint32_t col = s.state == 1 ? t.success : s.state == 2 ? t.danger : t.accent;
        gfx_draw_text(x, y + i * 20, tag, col);
        gfx_draw_text(x + 80, y + i * 20, s.label, s.state == 0 ? t.text : t.text_muted, 40);
    }
    const char* foot = "Virtual hardware: QEMU i386  |  Bochs VBE 1024x768x32";
    gfx_draw_text(w / 2 - gfx_text_width(foot) / 2, h - 36, foot, t.text_muted);
    fb_present();
}
}  // namespace

bool boot_splash_begin() {
    if (!fb_active() && !fb_init(1024, 768)) return false;
    active = true;
    count = 0;
    render();
    return true;
}

void boot_splash_step(const char* label) {
    if (!active) return;
    if (count == MAX_STEPS) {  // keep the newest lines
        for (int i = 1; i < MAX_STEPS; i++) steps[i - 1] = steps[i];
        count--;
    }
    shell_copy(steps[count].label, sizeof(steps[count].label), label);
    steps[count].state = 0;
    count++;
    render();
}

void boot_splash_done(bool ok) {
    if (!active || count == 0) return;
    steps[count - 1].state = ok ? 1 : 2;
    render();
}

void boot_splash_end() { active = false; }
