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
};

constexpr int MAX_WINDOWS = 10;
constexpr int TASKBAR_H = 44;

void desktop_run();  // initializes graphics/mouse and enters the desktop loop
void desktop_open_app(AppId app);
void desktop_open_editor_file(const char* path);
void desktop_open_image_file(const char* path);
void desktop_open_mypc_dir(const char* path);
void desktop_open_settings_tab(int tab);
void desktop_terminal_run(const char* cmd);
void desktop_notify(const char* title, const char* body);
bool desktop_take_screenshot(char* out_path, int cap);
void desktop_request_exit_to_cli();

// Shared app rendering & input callbacks (implemented in kernel/gui/apps.cpp).
void apps_init_state();
void app_draw(const Window& win, int cx, int cy, int cw, int ch);
void app_click(const Window& win, int rx, int ry, int cw, int ch, bool right_btn);
void app_key(const Window& win, int key);
