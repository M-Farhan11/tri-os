#include "kstat.h"
#include "keyboard.h"
#include <stdint.h>
#include "cpu.h"
#include "interrupts.h"
#include "ports.h"

namespace {
constexpr uint16_t DATA = 0x60, STATUS = 0x64;

// Scancode set 1, US layout. The index is the scancode; 0 means "ignore".
// Entries: 0x00 none, 0x01 Esc, digits, letters by row, 0x37 keypad *, 0x39 space.
const char normal[] =
    "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
const char shifted[] =
    "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

constexpr uint8_t LEFT_SHIFT = 0x2A, RIGHT_SHIFT = 0x36, CAPS_LOCK = 0x3A;
constexpr uint8_t KEYPAD_MINUS = 0x4A, KEYPAD_PLUS = 0x4E;

// Ring buffer: the interrupt handler writes head, keyboard_read writes tail.
constexpr uint32_t BUFFER_SIZE = 128;
volatile int buffer[BUFFER_SIZE];
volatile uint32_t head, tail;

bool shift, caps, extended, ctrl, alt;

int mods() { return (ctrl ? KEY_CTRL : 0) | (alt ? KEY_ALT : 0); }

void push_key(int key) {
    uint32_t next = (head + 1) % BUFFER_SIZE;
    if (next == tail) return;  // full: drop the key
    buffer[head] = key;
    head = next;
}

int translate_extended(uint8_t code) {
    switch (code) {
        case 0x48: return KEY_UP;
        case 0x50: return KEY_DOWN;
        case 0x4B: return KEY_LEFT;
        case 0x4D: return KEY_RIGHT;
        case 0x47: return KEY_HOME;
        case 0x4F: return KEY_END;
        case 0x53: return KEY_DELETE;
        case 0x1C: return '\n';  // keypad Enter
        case 0x35: return '/';   // keypad /
        default: return 0;
    }
}

int translate(uint8_t code) {
    if (code == KEYPAD_MINUS) return '-';
    if (code == KEYPAD_PLUS) return '+';
    if (code >= sizeof(normal) - 1) return 0;
    char c = normal[code];
    bool letter = c >= 'a' && c <= 'z';
    return (letter ? shift != caps : shift) ? shifted[code] : c;
}

void on_key() {
    uint8_t code = inb(DATA);
    if (code == 0xE0) {  // prefix: the next byte is an extended key
        extended = true;
        return;
    }
    bool released = code & 0x80;  // bit 7 marks a key release
    code &= 0x7F;

    if (extended) {
        extended = false;
        if (code == 0x1D) { ctrl = !released; return; }  // right Ctrl
        if (code == 0x38) { alt = !released; return; }   // right Alt (AltGr)
        if (code == 0x5B || code == 0x5C) {               // Windows / Super key
            if (!released) push_key(KEY_SUPER);
            return;
        }
        int key = released ? 0 : translate_extended(code);
        if (key) push_key(key | mods());
        return;
    }
    if (code == 0x1D) { ctrl = !released; return; }  // left Ctrl
    if (code == 0x38) { alt = !released; return; }   // left Alt
    if (code == LEFT_SHIFT || code == RIGHT_SHIFT) {
        shift = !released;
        return;
    }
    if (released) return;
    if (code == CAPS_LOCK) {
        caps = !caps;
        return;
    }
    if (mods() && code < sizeof(normal) - 1 && normal[code]) {
        push_key(normal[code] | mods());
        return;
    }
    int key = translate(code);
    if (key) push_key(key);
}
}  // namespace

void keyboard_init() {
    while (inb(STATUS) & 1) inb(DATA);  // discard keys pressed during boot
    irq_install(1, on_key);
}

int keyboard_poll() {
    InterruptLock lock;
    if (head == tail) return 0;
    int key = buffer[tail];
    tail = (tail + 1) % BUFFER_SIZE;
    return key;
}

int keyboard_read() {
    for (;;) {
        cpu_disable_interrupts();  // no key may arrive between check and sleep
        if (head != tail) break;
        kstat_idle_wait(cpu_wait);
    }
    int key = buffer[tail];
    tail = (tail + 1) % BUFFER_SIZE;
    cpu_enable_interrupts();
    return key;
}
