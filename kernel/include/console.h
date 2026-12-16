// Formatted output to the screen and the serial port.
#pragma once

void console_putc(char c);
void console_write(const char* text);
void console_set_sink(void (*sink)(char));  // optional redirect (used by GUI Terminal)

// Supports %c %s %d %u %x %p %%, a width, and the flags '-' (left align) and '0'.
[[gnu::format(printf, 1, 2)]] void kprintf(const char* format, ...);
