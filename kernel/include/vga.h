// VGA text mode, 80x25 characters.
#pragma once
#include <stdint.h>

enum class Color : uint8_t {
    Black, Blue, Green, Cyan, Red, Magenta, Brown, LightGray,
    DarkGray, LightBlue, LightGreen, LightCyan, LightRed, LightMagenta, Yellow, White,
};

void vga_init();
void vga_clear();
void vga_putc(char c);
// White on blue at a fixed place. Does not move the cursor; must fit on the line.
void vga_write_at(int at_row, int at_column, const char* text);
// Move the hardware cursor by delta characters without erasing screen cells.
void vga_move_cursor(int delta);
void vga_set_color(Color foreground, Color background);
Color vga_foreground();
Color vga_background();
