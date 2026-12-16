#include "serial.h"
#include "ports.h"

namespace {
constexpr uint16_t COM1 = 0x3F8;
constexpr int WAIT_LIMIT = 100000;  // do not hang forever if there is no port
}

void serial_init() {
    outb(COM1 + 1, 0x00);  // no serial interrupts, we poll
    outb(COM1 + 3, 0x80);  // DLAB on: the next two ports set the speed
    outb(COM1 + 0, 0x01);  // divisor 1 = 115200 baud
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);  // DLAB off, 8 data bits, no parity, 1 stop bit
    outb(COM1 + 2, 0xC7);  // enable and clear the FIFOs
}

void serial_putc(char c) {
    for (int i = 0; i < WAIT_LIMIT; i++) {
        if (inb(COM1 + 5) & 0x20) break;  // transmitter ready
    }
    outb(COM1, static_cast<uint8_t>(c));
}
