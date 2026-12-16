// "Alex" assistant: polls the host voice/LLM bridge over plain HTTP (QEMU SLIRP 10.0.2.2:8765)
// and executes its action plan through the same desktop/app paths a mouse click would use.
// Keys, microphone, speech and HTTPS live on the host (tools/alex_bridge.py), never in the kernel.
#include "desktop.h"
#include "asmlib.h"
#include "audio.h"
#include "integrity.h"
#include "clipboard.h"
#include "auth.h"
#include "keyboard.h"
#include "kstat.h"
#include "net.h"
#include "pmm.h"
#include "ramfs.h"
#include "rtc.h"
#include "shell.h"
#include "timer.h"
#include "ui.h"

namespace {
constexpr const char* BRIDGE = "http://10.0.2.2:8765";
constexpr uint32_t POLL_ONLINE = 40;    // 400 ms while the bridge is idle
constexpr uint32_t POLL_BUSY = 10;      // 100 ms while it is listening or thinking: a plan is coming
constexpr uint32_t POLL_OFFLINE = 500;  // 5 s back-off so a missing bridge never stalls the desktop
constexpr int LOG_LINES = 32, LOG_COLS = 72, RES_CAP = 200;

enum class Who : uint8_t { User, Alex, Act, Err };

struct AlexState {
    bool online;
    bool busy;  // a plan is executing / awaiting the host's speech
    char provider[10];
    char host_state[12];
    char keys[24];
    char log[LOG_LINES][LOG_COLS];
    Who who[LOG_LINES];
    int count, scroll;
    char input[96];
    uint32_t next_poll;
    // A non-allowlisted shell command waits here until the user clicks Allow or Deny.
    char pending_cmd[128];
    uint32_t pending_id;
    char pending_say[RES_CAP];
} alex = {};

char http_buf[2048];

void add_log(Who who, const char* text) {
    int idx = alex.count % LOG_LINES;
    shell_copy(alex.log[idx], LOG_COLS, text);
    alex.who[idx] = who;
    alex.count++;
    alex.scroll = 0;
}

void url_append(char* out, int& p, int cap, const char* s) {
    const char* hex = "0123456789ABCDEF";
    for (; s && *s && p < cap - 4; s++) {
        char c = *s;
        bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                     c == '-' || c == '_' || c == '.';
        if (plain) { out[p++] = c; continue; }
        out[p++] = '%';
        out[p++] = hex[(static_cast<uint8_t>(c) >> 4) & 0xF];
        out[p++] = hex[static_cast<uint8_t>(c) & 0xF];
    }
    out[p] = '\0';
}

// GET a bridge path and return the response body (after the HTTP headers), or nullptr.
const char* bridge_get(const char* path) {
    char url[200]; int p = 0;
    ui_fmt_s(url, p, sizeof(url), BRIDGE);
    ui_fmt_s(url, p, sizeof(url), path);
    int len = 0;
    if (net_http_get(url, http_buf, sizeof(http_buf), &len) != HttpStatus::Ok) return nullptr;
    for (int i = 0; i + 3 < len; i++) {
        if (http_buf[i] == '\r' && http_buf[i + 1] == '\n' && http_buf[i + 2] == '\r' && http_buf[i + 3] == '\n')
            return http_buf + i + 4;
    }
    return nullptr;
}

bool starts(const char* s, const char* pfx) { return memcmp(s, pfx, strlen(pfx)) == 0; }

// Commands that only read state run without asking; anything else needs an explicit Allow click.
bool cmd_is_safe(const char* cmd) {
    static const char* const SAFE[] = {"ls", "cat", "pwd", "df", "mem", "pages", "help", "echo", "about",
                                       "history", "uptime", "dmesg", "net", "ping", "ps", "calc", "cpuid",
                                       "regs", "strlen"};
    char word[16]; int n = 0;
    while (cmd[n] && cmd[n] != ' ' && n < 15) { word[n] = cmd[n]; n++; }
    word[n] = '\0';
    for (const char* s : SAFE) if (strcmp(word, s) == 0) return true;
    return false;
}

bool open_app_by_name(const char* name) {
    AppId app = desktop_app_from_key(name);
    if (app == AppId::Count) return false;
    desktop_open_app(app);
    return true;
}

// "close,calc" / "left,this" / "focus,settings": window op then app key ("this" = focused window).
bool window_action(const char* arg, char* res, int cap) {
    char op[12]; int n = 0;
    while (arg[n] && arg[n] != ',' && n < 11) { op[n] = arg[n]; n++; }
    op[n] = '\0';
    const char* key = arg[n] == ',' ? arg + n + 1 : "this";
    WinOp wop;
    if (!desktop_winop_from_name(op, &wop)) { shell_copy(res, cap, "unknown window operation"); return false; }
    AppId app = strcmp(key, "this") == 0 ? AppId::Count : desktop_app_from_key(key);
    if (app == AppId::Count && strcmp(key, "this") != 0) { shell_copy(res, cap, "unknown app"); return false; }
    if (!desktop_window_op(app, wop)) { shell_copy(res, cap, "that app is not open"); return false; }
    shell_copy(res, cap, key);
    return true;
}

void sys_status(char* res, int cap) {
    int p = 0;
    PmmStats pm = pmm_stats();
    ui_fmt_u(res, p, cap, pm.free_frames >> 8);  // 4 KB frames -> MB
    ui_fmt_s(res, p, cap, " MB RAM free of ");
    ui_fmt_u(res, p, cap, pm.total_frames >> 8);
    ui_fmt_s(res, p, cap, " MB, IP ");
    char ip[16]; net_format_ipv4(net_stats().ip, ip, sizeof(ip));
    ui_fmt_s(res, p, cap, net_stats().dhcp_ok ? ip : "not configured");
    DateTime dt = rtc_now();
    ui_fmt_s(res, p, cap, ", time ");
    if (dt.hour < 10) ui_fmt_s(res, p, cap, "0");
    ui_fmt_u(res, p, cap, dt.hour); ui_fmt_s(res, p, cap, ":");
    if (dt.minute < 10) ui_fmt_s(res, p, cap, "0");
    ui_fmt_u(res, p, cap, dt.minute);
}

uint32_t parse_u32(const char* s) {
    uint32_t v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + static_cast<uint32_t>(*s++ - '0');
    return v;
}

// Look up "key=value" inside a comma list such as "dark=1,wallpaper=3,accent=orange".
bool kv(const char* list, const char* key, char* out, int cap) {
    int kl = static_cast<int>(strlen(key));
    for (const char* p = list; *p; ) {
        if (memcmp(p, key, static_cast<size_t>(kl)) == 0 && p[kl] == '=') {
            p += kl + 1;
            int n = 0;
            while (*p && *p != ',' && n < cap - 1) out[n++] = *p++;
            out[n] = '\0';
            return true;
        }
        while (*p && *p != ',') p++;
        if (*p == ',') p++;
    }
    return false;
}

// Runs one "op:arg" action. Returns false when the action was refused; res gets a short result.
bool run_action(const char* act, char* res, int cap, uint32_t id, const char* say) {
    char op[20]; int n = 0;
    while (act[n] && act[n] != ':' && n < 19) { op[n] = act[n]; n++; }
    op[n] = '\0';
    const char* arg = act[n] == ':' ? act + n + 1 : "";
    res[0] = '\0';
    char line[LOG_COLS]; int lp = 0;

    if (strcmp(op, "open_app") == 0) {
        if (!open_app_by_name(arg)) { shell_copy(res, cap, "unknown app"); return false; }
        ui_fmt_s(line, lp, LOG_COLS, "Opened "); ui_fmt_s(line, lp, LOG_COLS, arg);
        shell_copy(res, cap, arg);
    } else if (strcmp(op, "window") == 0) {
        if (!window_action(arg, res, cap)) return false;
        ui_fmt_s(line, lp, LOG_COLS, "Window "); ui_fmt_s(line, lp, LOG_COLS, arg);
    } else if (strcmp(op, "app_tab") == 0) {  // "settings,network"
        char key[12]; int k = 0;
        while (arg[k] && arg[k] != ',' && k < 11) { key[k] = arg[k]; k++; }
        key[k] = '\0';
        const char* tab = arg[k] == ',' ? arg + k + 1 : "";
        AppId app = desktop_app_from_key(key);
        if (app == AppId::Count || !desktop_open_app_tab(app, tab)) { shell_copy(res, cap, "no such tab"); return false; }
        shell_copy(res, cap, desktop_app_tab(app));
        ui_fmt_s(line, lp, LOG_COLS, "Opened "); ui_fmt_s(line, lp, LOG_COLS, key);
        ui_fmt_s(line, lp, LOG_COLS, " > "); ui_fmt_s(line, lp, LOG_COLS, res);
    } else if (strcmp(op, "desk") == 0) {
        int d = static_cast<int>(parse_u32(arg));
        if (strcmp(arg, "next") == 0) d = desktop_current_desk() + 1;
        else if (strcmp(arg, "prev") == 0) d = desktop_current_desk() - 1;
        else if (d < 1 || d > DESKTOPS) { shell_copy(res, cap, "desktop must be 1-4"); return false; }
        desktop_set_desk(d);
        int rp = 0;
        ui_fmt_u(res, rp, cap, static_cast<uint32_t>(desktop_current_desk()));
        ui_fmt_s(line, lp, LOG_COLS, "Switched to desktop "); ui_fmt_s(line, lp, LOG_COLS, res);
    } else if (strcmp(op, "calc_seq") == 0) {
        for (const char* k = arg; *k; k++) {
            bool ok = (*k >= '0' && *k <= '9') || *k == '+' || *k == '-' || *k == '*' || *k == '/' ||
                      *k == '=' || *k == 'C';
            if (!ok) { shell_copy(res, cap, "invalid calculator keys"); return false; }
        }
        shell_copy(res, cap, desktop_calc_sequence(arg));
        ui_fmt_s(line, lp, LOG_COLS, "Pressed "); ui_fmt_s(line, lp, LOG_COLS, arg);
        ui_fmt_s(line, lp, LOG_COLS, " -> "); ui_fmt_s(line, lp, LOG_COLS, res);
    } else if (strcmp(op, "terminal_run") == 0) {
        if (!*arg || strlen(arg) > 120) { shell_copy(res, cap, "command too long"); return false; }
        if (!cmd_is_safe(arg)) {
            // Command preview + explicit authorization before anything that changes state.
            shell_copy(alex.pending_cmd, sizeof(alex.pending_cmd), arg);
            alex.pending_id = id;
            shell_copy(alex.pending_say, sizeof(alex.pending_say), say);
            ui_fmt_s(line, lp, LOG_COLS, "Needs approval: "); ui_fmt_s(line, lp, LOG_COLS, arg);
            add_log(Who::Act, line);
            shell_copy(res, cap, "awaiting approval");
            return true;
        }
        desktop_terminal_capture(arg, res, cap);
        ui_fmt_s(line, lp, LOG_COLS, "Ran "); ui_fmt_s(line, lp, LOG_COLS, arg);
    } else if (strcmp(op, "mypc_open") == 0) {
        desktop_open_mypc_dir(arg);
        ui_fmt_s(line, lp, LOG_COLS, "Opened folder /"); ui_fmt_s(line, lp, LOG_COLS, arg);
        shell_copy(res, cap, arg[0] ? arg : "/");
    } else if (strcmp(op, "browser_open") == 0) {
        desktop_open_browser_url(arg);
        ui_fmt_s(line, lp, LOG_COLS, "Browsed "); ui_fmt_s(line, lp, LOG_COLS, arg);
        shell_copy(res, cap, arg);
    } else if (strcmp(op, "settings_display") == 0) {
        char v[12];
        if (kv(arg, "dark", v, sizeof(v))) gfx_set_dark(v[0] == '1');
        if (kv(arg, "wallpaper", v, sizeof(v))) gfx_set_wallpaper(static_cast<int>(parse_u32(v) & 3));
        if (kv(arg, "accent", v, sizeof(v))) {
            if (strcmp(v, "blue") == 0) gfx_set_accent(0xFF3B82F6);
            else if (strcmp(v, "orange") == 0) gfx_set_accent(0xFFE95420);
            else if (strcmp(v, "green") == 0) gfx_set_accent(0xFF10B981);
            else if (strcmp(v, "violet") == 0) gfx_set_accent(0xFF8B5CF6);
        }
        desktop_open_settings_tab(0);
        shell_copy(line, LOG_COLS, "Updated display settings");
        shell_copy(res, cap, "display updated");
    } else if (strcmp(op, "screenshot") == 0) {
        char path[FS_MAX_NAME + 1];
        if (!desktop_take_screenshot(path, sizeof(path))) { shell_copy(res, cap, "screenshot failed"); return false; }
        desktop_open_image_file(path);
        ui_fmt_s(line, lp, LOG_COLS, "Saved "); ui_fmt_s(line, lp, LOG_COLS, path);
        shell_copy(res, cap, path);
    } else if (strcmp(op, "query") == 0) {  // read-only live data
        if (!diag_query(arg, res, cap)) { shell_copy(res, cap, "unknown query"); return false; }
        ui_fmt_s(line, lp, LOG_COLS, "Checked "); ui_fmt_s(line, lp, LOG_COLS, arg);
    } else if (strcmp(op, "sys_status") == 0) {
        sys_status(res, cap);
        shell_copy(line, LOG_COLS, res);
    } else if (strcmp(op, "type_text") == 0) {  // dictation goes only into the Text Editor
        if (!open_app_by_name("editor")) { shell_copy(res, cap, "editor unavailable"); return false; }
        int added = editor_append(arg);
        if (!added) { shell_copy(res, cap, "editor is full or text empty"); return false; }
        ui_fmt_s(line, lp, LOG_COLS, "Typed "); ui_fmt_u(line, lp, LOG_COLS, static_cast<uint32_t>(added));
        ui_fmt_s(line, lp, LOG_COLS, " characters into the editor");
        int rp = 0;
        ui_fmt_u(res, rp, cap, static_cast<uint32_t>(added));
    } else if (strcmp(op, "copy_from") == 0) {  // same path as Ctrl+C in that app
        AppId app = desktop_app_from_key(arg);
        char buf[CLIP_TEXT];
        const char* text = app == AppId::Count ? nullptr : app_copy_text(app, buf, sizeof(buf));
        if (!text || !*text) { shell_copy(res, cap, "nothing to copy there"); return false; }
        clip_copy(app, text);
        ui_fmt_s(line, lp, LOG_COLS, "Copied from "); ui_fmt_s(line, lp, LOG_COLS, arg);
        shell_copy(res, cap, "copied");  // never echo the text: it would be spoken and logged
    } else if (strcmp(op, "notify") == 0) {  // reminder toast: printable text only, length capped
        char text[81]; int t = 0;
        for (const char* c = arg; *c && t < 80; c++) text[t++] = (*c >= 32 && *c < 127) ? *c : ' ';
        text[t] = '\0';
        if (!t) { shell_copy(res, cap, "empty reminder"); return false; }
        desktop_notify("Alex reminder", text);
        ui_fmt_s(line, lp, LOG_COLS, "Reminder: "); ui_fmt_s(line, lp, LOG_COLS, text);
        shell_copy(res, cap, "shown");
    } else if (strcmp(op, "lock_screen") == 0) {
        auth_lock();
        shell_copy(line, LOG_COLS, "Locked the session");
        shell_copy(res, cap, "locked");
    } else {
        ui_fmt_s(line, lp, LOG_COLS, "Refused unknown action "); ui_fmt_s(line, lp, LOG_COLS, op);
        add_log(Who::Err, line);
        shell_copy(res, cap, "unsupported action");
        return false;
    }
    add_log(Who::Act, line);
    kstats.alex_actions++;
    audit_log("ALEX_ACT", act);
    return true;
}

void format_reply(const char* say, const char* res, char* out, int cap) {
    int p = 0;
    for (const char* s = say; *s && p < cap - 1; ) {
        if (starts(s, "{user}")) { ui_fmt_s(out, p, cap, auth_username()); s += 6; }
        else if (starts(s, "{result}")) { ui_fmt_s(out, p, cap, res); s += 8; }
        else out[p++] = *s++;
    }
    out[p < cap ? p : cap - 1] = '\0';
}

void send_ack(uint32_t id, bool ok, const char* res) {
    char path[512]; int p = 0;
    ui_fmt_s(path, p, sizeof(path), "/ack?id=");
    ui_fmt_u(path, p, sizeof(path), id);
    ui_fmt_s(path, p, sizeof(path), ok ? "&ok=1&res=" : "&ok=0&res=");
    url_append(path, p, 500, res);  // net_http_get caps the request path at ~520 chars
    bridge_get(path);
}

void finish(uint32_t id, bool ok, const char* say, const char* res) {
    char reply[RES_CAP];
    format_reply(say[0] ? say : "{result}", res, reply, sizeof(reply));
    if (reply[0]) {
        add_log(ok ? Who::Alex : Who::Err, reply);
        desktop_notify("Alex", reply);
    }
    if (ok) audio_beep(784, 60);
    send_ack(id, ok, res);
}

void execute_plan(char* body) {
    uint32_t id = 0;
    char say[RES_CAP] = "";
    char res[RES_CAP] = "";
    bool ok = true;
    // Pass 1: headers. Pass 2: actions in order (SAY may follow the actions on the wire).
    for (char* line = body; line && *line; ) {
        char* nl = line;
        while (*nl && *nl != '\n' && *nl != '\r') nl++;
        char saved = *nl; *nl = '\0';
        if (starts(line, "ID=")) id = parse_u32(line + 3);
        else if (starts(line, "PROVIDER=")) shell_copy(alex.provider, sizeof(alex.provider), line + 9);
        else if (starts(line, "STATE=")) shell_copy(alex.host_state, sizeof(alex.host_state), line + 6);
        else if (starts(line, "KEYS=")) shell_copy(alex.keys, sizeof(alex.keys), line + 5);
        else if (starts(line, "SAY=")) shell_copy(say, sizeof(say), line + 4);
        else if (starts(line, "HEARD=")) add_log(Who::User, line + 6);
        *nl = saved;
        line = *nl ? nl + 1 : nullptr;
    }
    if (!id) return;  // "NONE": nothing queued

    if (!auth_is_logged_in() || auth_is_locked()) {
        add_log(Who::Err, "Refused: session is locked. Sign in first.");
        send_ack(id, false, "locked");
        return;
    }
    alex.busy = true;
    for (char* line = body; line && *line && ok; ) {
        char* nl = line;
        while (*nl && *nl != '\n' && *nl != '\r') nl++;
        char saved = *nl; *nl = '\0';
        if (starts(line, "ACT=")) {
            ok = run_action(line + 4, res, sizeof(res), id, say);
            if (alex.pending_cmd[0]) { *nl = saved; return; }  // shortcut: actions after an approval prompt are dropped
        }
        *nl = saved;
        line = *nl ? nl + 1 : nullptr;
    }
    finish(id, ok, say, res);
    alex.busy = false;
}

void resolve_pending(bool allow) {
    char res[RES_CAP] = "denied by user";
    char line[LOG_COLS]; int lp = 0;
    if (allow) {
        desktop_terminal_capture(alex.pending_cmd, res, sizeof(res));
        audit_log("ALEX_APPROVED", alex.pending_cmd);
        ui_fmt_s(line, lp, LOG_COLS, "Ran "); ui_fmt_s(line, lp, LOG_COLS, alex.pending_cmd);
        add_log(Who::Act, line);
    } else {
        audit_log("ALEX_DENIED", alex.pending_cmd);
    }
    alex.pending_cmd[0] = '\0';
    finish(alex.pending_id, allow, allow ? alex.pending_say : "", res);
    alex.busy = false;
}

void submit_prompt() {
    if (!alex.input[0]) return;
    add_log(Who::User, alex.input);
    char path[180]; int p = 0;
    ui_fmt_s(path, p, sizeof(path), "/prompt?user=");
    url_append(path, p, sizeof(path), auth_username());
    ui_fmt_s(path, p, sizeof(path), "&text=");
    url_append(path, p, 148, alex.input);
    if (!bridge_get(path)) add_log(Who::Err, "Bridge offline: run python tools/alex_bridge.py on the host");
    alex.input[0] = '\0';
    alex.next_poll = timer_ticks() + 20;
}

uint32_t who_color(Who w) {
    const Theme& t = gfx_theme();
    switch (w) {
        case Who::User: return t.accent;
        case Who::Act: return t.text_muted;
        case Who::Err: return t.danger;
        default: return t.text;
    }
}
}  // namespace

bool alex_online() { return alex.online; }

// Terminal "alex <request>": the same path as typing into the Alex window.
bool alex_submit(const char* text) {
    shell_copy(alex.input, sizeof(alex.input), text);
    int before = alex.count;
    submit_prompt();
    return alex.count == before + 1;  // only the user's line was logged: no "Bridge offline" error
}

uint32_t alex_revision() {
    uint32_t h = static_cast<uint32_t>(alex.count) * 2u + (alex.online ? 1u : 0u);
    for (const char* c = alex.host_state; *c; c++) h = h * 31u + static_cast<uint8_t>(*c);
    return h * 31u + static_cast<uint8_t>(alex.pending_cmd[0]) + (alex.busy ? 7u : 0u);
}

const char* alex_badge() {
    if (!alex.online) return "Alex Off";
    if (alex.busy || alex.pending_cmd[0] || strcmp(alex.host_state, "listening") == 0 ||
        strcmp(alex.host_state, "thinking") == 0 || strcmp(alex.host_state, "speaking") == 0)
        return "Alex Active";
    return "Alex Ready";
}

// Security counters as last delivered to the bridge. Zero at boot, so failures before the first
// sign-in are reported on the first poll. Only a poll that reached the bridge advances them.
struct SecuritySnapshot { uint32_t fim, login_fail; bool integrity_bad; };
SecuritySnapshot sec_reported = {};

SecuritySnapshot security_now() {
    const IntegrityReport& ir = integrity_last();
    return {kstats.fim_violations, kstats.login_fail,
            ir.manifest && !(ir.boot_ok && ir.kernel_ok && ir.runtime_ok)};
}

// What the user is looking at, sent with every poll so the bridge can resolve "this", "here",
// "go back to settings" without a round trip: focus=settings/Network;wins=settings*,calc;desk=1;cpu=12;mem=30
void screen_context(char* out, int cap) {
    int p = 0, cpu = 0, mem = 0;
    AppId f = desktop_focused_app();
    ui_fmt_s(out, p, cap, "focus=");
    ui_fmt_s(out, p, cap, f == AppId::Count ? "desktop" : desktop_app_key(f));
    if (f != AppId::Count && desktop_app_tab(f)[0]) { ui_fmt_s(out, p, cap, "/"); ui_fmt_s(out, p, cap, desktop_app_tab(f)); }
    char w[120];
    desktop_describe_windows(w, sizeof(w));
    ui_fmt_s(out, p, cap, ";wins="); ui_fmt_s(out, p, cap, w);
    ui_fmt_s(out, p, cap, ";desk="); ui_fmt_u(out, p, cap, static_cast<uint32_t>(desktop_current_desk()));
    diag_load(&cpu, &mem);
    ui_fmt_s(out, p, cap, ";cpu="); ui_fmt_u(out, p, cap, static_cast<uint32_t>(cpu));
    ui_fmt_s(out, p, cap, ";mem="); ui_fmt_u(out, p, cap, static_cast<uint32_t>(mem));
    // New security events since the last delivered poll: the bridge speaks them once.
    SecuritySnapshot now = security_now();
    bool fim = now.fim > sec_reported.fim, login = now.login_fail > sec_reported.login_fail;
    bool integ = now.integrity_bad && !sec_reported.integrity_bad;
    if (fim || login || integ) {
        ui_fmt_s(out, p, cap, ";alert=");
        if (fim) { ui_fmt_s(out, p, cap, "fim:"); ui_fmt_u(out, p, cap, now.fim); ui_fmt_s(out, p, cap, ","); }
        if (login) { ui_fmt_s(out, p, cap, "login:"); ui_fmt_u(out, p, cap, now.login_fail - sec_reported.login_fail); ui_fmt_s(out, p, cap, ","); }
        if (integ) ui_fmt_s(out, p, cap, "integrity:1,");
    }
    if (auth_is_locked()) ui_fmt_s(out, p, cap, ";locked");  // the bridge must not promise actions
}

void alex_tick() {
    if (!auth_is_logged_in() || alex.pending_cmd[0]) return;
    if (static_cast<int32_t>(timer_ticks() - alex.next_poll) < 0) return;
    char path[400]; int p = 0;
    ui_fmt_s(path, p, sizeof(path), "/next?user=");
    url_append(path, p, sizeof(path), auth_username());
    char ctx[240];
    SecuritySnapshot sec = security_now();
    screen_context(ctx, sizeof(ctx));
    ui_fmt_s(path, p, sizeof(path), "&ctx=");
    url_append(path, p, sizeof(path), ctx);
    const char* body = bridge_get(path);
    bool was = alex.online;
    alex.online = body != nullptr;
    if (body) sec_reported = sec;  // delivered: report only newer events next time
    if (alex.online != was) add_log(alex.online ? Who::Act : Who::Err,
                                    alex.online ? "Bridge connected at 10.0.2.2:8765" : "Bridge disconnected");
    if (body) execute_plan(const_cast<char*>(body));  // also refreshes host_state
    bool busy = strcmp(alex.host_state, "listening") == 0 || strcmp(alex.host_state, "thinking") == 0;
    alex.next_poll = timer_ticks() + (!alex.online ? POLL_OFFLINE : busy ? POLL_BUSY : POLL_ONLINE);
}

void alex_draw(int cx, int cy, int cw, int ch) {
    const Theme& t = gfx_theme();
    // Header: status, provider badge, push-to-talk.
    gfx_fill_rect(cx, cy, cw, 44, t.surface_alt);
    gfx_draw_icon(cx + 10, cy + 10, 24, IconId::Assistant);
    gfx_draw_text(cx + 42, cy + 6, alex_badge(), alex.online ? t.text : t.text_muted);
    char st[48]; int sp = 0;
    ui_fmt_s(st, sp, sizeof(st), alex.online ? "10.0.2.2:8765  " : "Bridge offline  ");
    ui_fmt_s(st, sp, sizeof(st), alex.host_state[0] ? alex.host_state : "idle");
    gfx_draw_text(cx + 42, cy + 24, st, t.text_muted);
    char badge[16]; int bp = 0;
    ui_fmt_s(badge, bp, sizeof(badge), "[");
    ui_fmt_s(badge, bp, sizeof(badge), alex.provider[0] ? alex.provider : "NONE");
    ui_fmt_s(badge, bp, sizeof(badge), "]");
    for (int i = 1; badge[i]; i++) if (badge[i] >= 'a' && badge[i] <= 'z') badge[i] = static_cast<char>(badge[i] - 32);
    bool local = strcmp(alex.provider, "local") == 0;
    gfx_draw_text(cx + cw - 196, cy + 14, badge, alex.provider[0] ? (local ? t.success : t.accent) : t.text_muted);
    ui_btn(cx + cw - 96, cy + 9, 86, 26, "Listen", alex.online);

    // Transcript.
    int top = cy + 52, bottom = cy + ch - (alex.pending_cmd[0] ? 76 : 40);
    int vis = (bottom - top - 8) / 18;
    int total = alex.count < LOG_LINES ? alex.count : LOG_LINES;
    int max_scroll = total > vis ? total - vis : 0;
    if (alex.scroll > max_scroll) alex.scroll = max_scroll;
    gfx_round_rect(cx + 8, top, cw - 28, bottom - top, 3, t.surface, t.border);
    int first = total - vis - alex.scroll;
    if (first < 0) first = 0;
    int base = alex.count > LOG_LINES ? alex.count - LOG_LINES : 0;
    if (total == 0) {
        gfx_draw_text(cx + 18, top + 10, "Type a request below or click Listen.", t.text_muted);
        gfx_draw_text(cx + 18, top + 28, "Try: open calculator and add 2 + 2", t.text_muted);
    }
    for (int r = 0; r < vis && first + r < total; r++) {
        int idx = (base + first + r) % LOG_LINES;
        const char* tag = alex.who[idx] == Who::User ? "You  " : alex.who[idx] == Who::Alex ? "Alex " : "     ";
        gfx_draw_text(cx + 16, top + 6 + r * 18, tag, t.text_muted);
        gfx_draw_text(cx + 56, top + 6 + r * 18, alex.log[idx], who_color(alex.who[idx]), (cw - 92) / FONT_W);
    }
    ui_scrollbar(cx + cw - 16, top, bottom - top, max_scroll - alex.scroll, vis, total);

    // Approval bar: shows the exact command before it runs.
    if (alex.pending_cmd[0]) {
        gfx_round_rect(cx + 8, bottom + 6, cw - 16, 30, 3, t.surface_alt, t.warning);
        gfx_draw_text(cx + 16, bottom + 13, "Run:", t.warning);
        gfx_draw_text(cx + 56, bottom + 13, alex.pending_cmd, t.text, (cw - 240) / FONT_W);
        ui_btn(cx + cw - 172, bottom + 9, 76, 24, "Allow", true);
        ui_btn(cx + cw - 90, bottom + 9, 76, 24, "Deny", false, true);
    }
    ui_box(cx + 8, cy + ch - 32, cw - 92, 26, alex.input, true);
    ui_btn(cx + cw - 78, cy + ch - 32, 70, 26, "Send", true);
}

void alex_click(int rx, int ry, int cw, int ch) {
    if (ui_in(rx, ry, cw - 96, 9, 86, 26)) {
        if (!bridge_get("/listen")) add_log(Who::Err, "Bridge offline: run python tools/alex_bridge.py on the host");
        else { shell_copy(alex.host_state, sizeof(alex.host_state), "listening"); alex.next_poll = timer_ticks(); }
        return;
    }
    int bottom = ch - 76;
    if (alex.pending_cmd[0]) {
        if (ui_in(rx, ry, cw - 172, bottom + 9, 76, 24)) { resolve_pending(true); return; }
        if (ui_in(rx, ry, cw - 90, bottom + 9, 76, 24)) { resolve_pending(false); return; }
    }
    if (ui_in(rx, ry, cw - 78, ch - 32, 70, 26)) submit_prompt();
}

void alex_key(int key) {
    if (key == '\n') { submit_prompt(); return; }
    if (key == KEY_UP) { alex.scroll++; return; }
    if (key == KEY_DOWN) { if (alex.scroll > 0) alex.scroll--; return; }
    ui_type_char(alex.input, sizeof(alex.input), key);
}
