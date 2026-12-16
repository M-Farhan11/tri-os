#include "clipboard.h"
#include "shell.h"
#include "timer.h"
#include "ui.h"

namespace {
constexpr int MAX_HIST = 10;
constexpr uint32_t SECRET_TTL = 3000;  // 30 s at 100 Hz

char current[CLIP_TEXT] = "";
uint32_t expires = 0;  // 0 = never
char hist[MAX_HIST][CLIP_TEXT];
int hist_count = 0;
int retention = 10;

bool looks_secret(const char* s) {
    return ui_contains_ci(s, "pass") || ui_contains_ci(s, "token") || ui_contains_ci(s, "secret") ||
           ui_contains_ci(s, "api_key") || ui_contains_ci(s, "key=");
}

void push_history(const char* s) {
    for (int i = 0; i < hist_count; i++) {
        if (strcmp(hist[i], s) == 0) {  // move an existing entry to the top
            for (int j = i; j > 0; j--) shell_copy(hist[j], CLIP_TEXT, hist[j - 1]);
            shell_copy(hist[0], CLIP_TEXT, s);
            return;
        }
    }
    if (hist_count < MAX_HIST) hist_count++;
    for (int j = hist_count - 1; j > 0; j--) shell_copy(hist[j], CLIP_TEXT, hist[j - 1]);
    shell_copy(hist[0], CLIP_TEXT, s);
    if (hist_count > retention) hist_count = retention;
}
}  // namespace

void clip_copy(AppId owner, const char* text) {
    if (!text || !*text || owner != desktop_focused_app()) return;
    shell_copy(current, CLIP_TEXT, text);
    bool secret = looks_secret(text);
    expires = secret ? timer_ticks() + SECRET_TTL : 0;
    if (!secret && retention) push_history(current);
}

const char* clip_paste(AppId requester) {
    if (requester != desktop_focused_app() || !current[0]) return nullptr;
    return current;
}

int clip_history_count() { return hist_count; }
const char* clip_history_at(int i) { return i >= 0 && i < hist_count ? hist[i] : ""; }

void clip_restore(int i) {
    if (i < 0 || i >= hist_count) return;
    shell_copy(current, CLIP_TEXT, hist[i]);
    expires = 0;
    push_history(current);
}

int clip_retention() { return retention; }

void clip_set_retention(int n) {
    retention = n < 0 ? 0 : n > MAX_HIST ? MAX_HIST : n;
    if (hist_count > retention) hist_count = retention;
}

void clip_clear_history() { hist_count = 0; }

void clip_tick() {
    if (expires && static_cast<int32_t>(timer_ticks() - expires) >= 0) {
        current[0] = '\0';
        expires = 0;
    }
}
