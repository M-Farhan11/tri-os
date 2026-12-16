// PS/2 keyboard (IRQ 1).
#pragma once

// Keys without an ASCII character, numbered above the ASCII range.
enum Key : int { KEY_UP = 0x100, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_DELETE };

void keyboard_init();
int keyboard_read();  // waits for a key; returns a character or a Key value
int keyboard_poll();  // non-blocking; returns 0 if buffer is empty
