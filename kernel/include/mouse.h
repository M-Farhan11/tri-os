// PS/2 mouse driver (IRQ 12, 3-byte packet protocol).
#pragma once
#include <stdint.h>

struct MouseState {
    int x, y;
    bool left, right, middle;
};

struct MouseEvent {
    int x, y;
    uint8_t buttons;      // bit 0 = left, bit 1 = right, bit 2 = middle
    uint8_t pressed;      // newly pressed since last event
    uint8_t released;     // newly released since last event
};

void mouse_init(int screen_w, int screen_h);
void mouse_set_bounds(int screen_w, int screen_h);
void mouse_set_speed(int scale_1_to_3);
int mouse_speed();
MouseState mouse_state();
bool mouse_poll(MouseEvent* out);
