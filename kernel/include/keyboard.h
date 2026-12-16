// PS/2 keyboard (IRQ 1).
#pragma once

// Keys without an ASCII character, numbered above the ASCII range.
enum Key : int { KEY_UP = 0x100, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_DELETE, KEY_SUPER };

// Modifier flags OR-ed onto a key while Ctrl / Alt is held: Ctrl+C arrives as KEY_CTRL | 'c'.
// Letters stay lower case under a modifier so shortcuts compare one value.
constexpr int KEY_CTRL = 0x1000;
constexpr int KEY_ALT  = 0x2000;
constexpr int KEY_MODS = KEY_CTRL | KEY_ALT;

void keyboard_init();
int keyboard_read();  // waits for a key; returns a character or a Key value
int keyboard_poll();  // non-blocking; returns 0 if buffer is empty
