// Desktop environment, window manager, notifications, and native GUI applications.
#pragma once
#include <stdint.h>
#include "gfx.h"

enum class AppId : int {
    MyPC = 0,
    Terminal,
    Browser,
    Settings,
    TaskMgr,
    Security,
    AppMgr,
    Editor,
    Calc,
    Recovery,
    ImageViewer,
    Assistant,  // "Alex" voice/text agent (kernel/gui/assistant.cpp)
    Diagnostics,  // System Diagnostics (kernel/gui/diagnostics.cpp)
    Count
};

struct Window {
    bool used;
    AppId app;
    const char* title;
    int x, y, w, h;
    int saved_x, saved_y, saved_w, saved_h;
    bool minimized;
    bool maximized;
    int z_order;
    int desk;      // virtual desktop 0..DESKTOPS-1
    bool snapped;  // half-screen snap; saved_* holds the floating geometry
};

constexpr int MAX_WINDOWS = 10;
constexpr int TASKBAR_H = 48;
constexpr int DESKTOPS = 4;

// Boot screen (kernel/gui/bootsplash.cpp): kernel_main() reports each real init stage.
bool boot_splash_begin();               // false when no VBE framebuffer: boot continues silently
void boot_splash_step(const char* label);  // stage started
void boot_splash_done(bool ok);         // stage finished
void boot_splash_end();

void desktop_run();  // initializes graphics/mouse and enters the desktop loop
void desktop_open_app(AppId app);
void desktop_open_editor_file(const char* path);
int editor_append(const char* text);  // Alex dictation; returns characters added
const char* app_copy_text(AppId app, char* buf, int cap);  // what Ctrl+C copies from an app
void desktop_open_image_file(const char* path);
void desktop_open_mypc_dir(const char* path);
void desktop_open_settings_tab(int tab);
void desktop_terminal_run(const char* cmd);
void desktop_notify(const char* title, const char* body);
bool desktop_take_screenshot(char* out_path, int cap);
void desktop_request_exit_to_cli();
// Keyboard shortcuts (rebindable from Settings > Keyboard).
int desktop_shortcut_count();
const char* desktop_shortcut_name(int i);
int desktop_shortcut_key(int i);
void desktop_shortcut_capture(int i);   // the next key combo pressed becomes this shortcut
int desktop_shortcut_capturing();       // index being rebound, or -1
void desktop_key_name(int key, char* out, int cap);

// Drag-and-drop: an app offers a file on mouse press; the desktop turns it into a drag after the
// pointer moves and delivers it with app_drop() to the window it is released over.
void desktop_offer_drag(const char* path);
AppId desktop_focused_app();
// Window service shared by Alex, the `win` command and shortcuts.
// App keys are short ASCII names ("calc", "settings"...); "this" or "" means the focused window.
enum class WinOp { Close, Minimize, Maximize, Restore, Front, SnapLeft, SnapRight };
AppId desktop_app_from_key(const char* key);  // AppId::Count when unknown
// Tab navigation for tabbed apps (Settings, Diagnostics, Security Center); names match by prefix.
bool desktop_open_app_tab(AppId app, const char* tab);  // opens the app; false when no such tab
const char* desktop_app_tab(AppId app);                 // current tab name, "" for untabbed apps
bool sys_app_set_tab(AppId app, const char* tab);
const char* sys_app_tab(AppId app);
bool diag_set_tab(const char* tab);
// Live one-line answer: cpu, mem, disk, net, tasks, uptime, time, windows, security.
bool diag_query(const char* topic, char* out, int cap);
void diag_load(int* cpu_pct, int* mem_pct);  // latest sample
void diag_prime();  // make sure at least one CPU sample exists (waits ~1 s in the CLI)
const char* diag_tab();
const char* desktop_app_key(AppId app);
bool desktop_window_op(AppId app, WinOp op);   // false when the app has no window
bool desktop_winop_from_name(const char* name, WinOp* out);
int desktop_describe_windows(char* out, int cap);  // "calc*,terminal@2": * focused, @n other desktop
int desktop_current_desk();                        // 1-based
void desktop_set_desk(int desk);                   // 1-based
uint32_t desktop_autolock_minutes();       // 0 = never
void desktop_set_autolock_minutes(uint32_t minutes);

// Hooks used by the Alex assistant to drive real apps (kernel/gui/apps_user.cpp).
const char* desktop_calc_sequence(const char* keys);           // returns the Calculator display
void desktop_terminal_capture(const char* cmd, char* out, int cap);  // runs in Terminal, copies last output lines
void desktop_open_browser_url(const char* url);

// Alex assistant (kernel/gui/assistant.cpp): polls the host bridge at 10.0.2.2:8765.
void alex_tick();  // call every desktop loop iteration; polling is rate-limited inside
bool alex_online();
uint32_t alex_revision();
bool alex_submit(const char* text);  // queue a typed request; false when the bridge is offline  // changes whenever anything the Alex UI shows changes
const char* alex_badge();  // "Off", "Ready", "Active"
void alex_draw(int cx, int cy, int cw, int ch);
void alex_click(int rx, int ry, int cw, int ch);
void alex_key(int key);

// System Diagnostics (kernel/gui/diagnostics.cpp).
void diag_sample();                     // bounded-history sampler; call every desktop loop iteration
int diag_report(char* out, int cap);    // plain-text report (also the `diag` shell command)
void audit_timeline(int x, int y, int w, int h, const char* filter, int skip);
void diag_draw(int cx, int cy, int cw, int ch);
void diag_click(int rx, int ry, int cw, int ch);
void diag_key(int key);

// Shared app rendering & input callbacks (implemented in kernel/gui/apps_user.cpp / apps_sys.cpp).
void apps_init_state();
void app_draw(const Window& win, int cx, int cy, int cw, int ch);
void app_click(const Window& win, int rx, int ry, int cw, int ch, bool right_btn);
void app_key(const Window& win, int key);
void app_drop(const Window& win, const char* path);
