#include "vga.h"
#include "cpu.h"
#include "ports.h"

namespace {
constexpr int WIDTH = 80;
constexpr int HEIGHT = 25;

// Each cell is 16 bits: low byte = character, high byte = colours.
// volatile because writes have an effect the compiler cannot see.
volatile uint16_t* const screen = reinterpret_cast<volatile uint16_t*>(0xB8000);

int row, column;
uint8_t attribute = 0x07;  // light gray on black

uint16_t cell(char c) {
    return static_cast<uint16_t>(static_cast<uint8_t>(c) | (attribute << 8));
}

// The blinking cursor is moved through the VGA controller's index/data ports.
void update_cursor() {
    uint16_t position = static_cast<uint16_t>(row * WIDTH + column);
    outb(0x3D4, 0x0E);
    outb(0x3D5, static_cast<uint8_t>(position >> 8));
    outb(0x3D4, 0x0F);
    outb(0x3D5, static_cast<uint8_t>(position & 0xFF));
}

void scroll() {
    for (int i = 0; i < WIDTH * (HEIGHT - 1); i++) screen[i] = screen[i + WIDTH];
    for (int i = WIDTH * (HEIGHT - 1); i < WIDTH * HEIGHT; i++) screen[i] = cell(' ');
    row = HEIGHT - 1;
}
}  // namespace

void vga_init() {
    vga_clear();
}

void vga_clear() {
    InterruptLock lock;
    for (int i = 0; i < WIDTH * HEIGHT; i++) screen[i] = cell(' ');
    row = column = 0;
    update_cursor();
}

void vga_putc(char c) {
    InterruptLock lock;
    if (c == '\n') {
        column = 0;
        row++;
    } else if (c == '\r') {
        column = 0;
    } else if (c == '\b') {
        // Step back one cell, across a line wrap if needed, and erase it.
        if (column > 0) {
            column--;
        } else if (row > 0) {
            row--;
            column = WIDTH - 1;
        }
        screen[row * WIDTH + column] = cell(' ');
    } else {
        screen[row * WIDTH + column] = cell(c);
        if (++column == WIDTH) {
            column = 0;
            row++;
        }
    }
    if (row == HEIGHT) scroll();
    update_cursor();
}

void vga_write_at(int at_row, int at_column, const char* text) {
    if (!text || at_row < 0 || at_row >= HEIGHT || at_column < 0 || at_column >= WIDTH) return;
    InterruptLock lock;
    volatile uint16_t* out = screen + at_row * WIDTH + at_column;
    while (*text && at_column < WIDTH) {
        *out++ = static_cast<uint16_t>(static_cast<uint8_t>(*text++) | 0x1F00);
        at_column++;
    }
}

void vga_move_cursor(int delta) {
    InterruptLock lock;
    int pos = row * WIDTH + column + delta;
    if (pos < 0) pos = 0;
    if (pos >= WIDTH * HEIGHT) pos = WIDTH * HEIGHT - 1;
    row = pos / WIDTH;
    column = pos % WIDTH;
    update_cursor();
}

void vga_set_color(Color foreground, Color background) {
    attribute = static_cast<uint8_t>(static_cast<int>(foreground) | (static_cast<int>(background) << 4));
}

Color vga_foreground() { return static_cast<Color>(attribute & 0x0F); }
Color vga_background() { return static_cast<Color>(attribute >> 4); }
