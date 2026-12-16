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
void vga_set_color(Color foreground, Color background);
Color vga_foreground();
Color vga_background();
