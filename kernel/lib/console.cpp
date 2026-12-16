#include "console.h"
#include <stdarg.h>
#include <stdint.h>
#include "cpu.h"
#include "serial.h"
#include "vga.h"

namespace {
void (*putc_sink)(char) = nullptr;
}

void console_set_sink(void (*sink)(char)) { putc_sink = sink; }

void console_putc(char c) {
    InterruptLock lock;
    if (putc_sink) {
        putc_sink(c);
        return;
    }
    vga_putc(c);
    if (c == '\n') serial_putc('\r');
    serial_putc(c);
    if (c == '\b') {  // a terminal only moves back, so erase explicitly
        serial_putc(' ');
        serial_putc('\b');
    }
}

void console_write(const char* text) {
    InterruptLock lock;
    while (*text) console_putc(*text++);
}

namespace {
void pad(char fill, int count) {
    while (count-- > 0) console_putc(fill);
}

void print_field(const char* text, int length, int width, bool left) {
    if (!left) pad(' ', width - length);
    for (int i = 0; i < length; i++) console_putc(text[i]);
    if (left) pad(' ', width - length);
}

void print_number(uint32_t value, uint32_t base, bool negative, int width, bool left, bool zero) {
    char digits[11];  // 32 bits need at most 10 decimal digits, plus a sign
    int start = sizeof(digits);
    do {
        digits[--start] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value);

    int length = static_cast<int>(sizeof(digits)) - start;
    if (zero && !left) {  // the sign goes before the zeros
        if (negative) console_putc('-');
        pad('0', width - length - negative);
        width = 0;
    } else if (negative) {
        digits[--start] = '-';
        length++;
    }
    print_field(digits + start, length, width, left);
}
}  // namespace

void kprintf(const char* format, ...) {
    InterruptLock lock;  // one call is never mixed with another task's output
    va_list args;
    va_start(args, format);
    for (; *format; format++) {
        if (*format != '%') {
            console_putc(*format);
            continue;
        }
        format++;
        bool left = false, zero = false;
        for (;; format++) {
            if (*format == '-') left = true;
            else if (*format == '0') zero = true;
            else break;
        }
        int width = 0;
        while (*format >= '0' && *format <= '9') width = width * 10 + (*format++ - '0');

        switch (*format) {
            case 'c': {
                char c = static_cast<char>(va_arg(args, int));
                print_field(&c, 1, width, left);
                break;
            }
            case 's': {
                const char* text = va_arg(args, const char*);
                if (!text) text = "(null)";
                int length = 0;
                while (text[length]) length++;
                print_field(text, length, width, left);
                break;
            }
            case 'd': {
                int value = va_arg(args, int);
                // Negate as unsigned: -INT_MIN does not fit in an int.
                uint32_t magnitude = value < 0 ? 0u - static_cast<uint32_t>(value) : value;
                print_number(magnitude, 10, value < 0, width, left, zero);
                break;
            }
            case 'u': print_number(va_arg(args, uint32_t), 10, false, width, left, zero); break;
            case 'x': print_number(va_arg(args, uint32_t), 16, false, width, left, zero); break;
            case 'p':
                console_write("0x");
                print_number(reinterpret_cast<uint32_t>(va_arg(args, void*)), 16, false, 8, false, true);
                break;
            case '%': console_putc('%'); break;
            case '\0': va_end(args); return;  // lone % at the end
            default: console_putc('%'); console_putc(*format); break;
        }
    }
    va_end(args);
}
