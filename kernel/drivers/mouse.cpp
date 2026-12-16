#include "mouse.h"
#include "cpu.h"
#include "interrupts.h"
#include "ports.h"

namespace {
constexpr uint16_t DATA = 0x60;
constexpr uint16_t STATUS = 0x64;
constexpr int WAIT_LIMIT = 100000;
constexpr int EVENT_CAP = 64;

int max_w = 1024, max_h = 768;
int speed = 1;
volatile int cur_x = 512, cur_y = 384;
volatile uint8_t cur_buttons = 0;

uint8_t packet[3];
int cycle = 0;

MouseEvent queue[EVENT_CAP];
volatile int q_head = 0, q_tail = 0;

void wait_write() {
    for (int i = 0; i < WAIT_LIMIT; i++) {
        if (!(inb(STATUS) & 2)) return;
    }
}

void wait_read() {
    for (int i = 0; i < WAIT_LIMIT; i++) {
        if (inb(STATUS) & 1) return;
    }
}

void write_mouse(uint8_t val) {
    wait_write();
    outb(STATUS, 0xD4);
    wait_write();
    outb(DATA, val);
}

uint8_t read_data() {
    wait_read();
    return inb(DATA);
}

void push_event(const MouseEvent& ev) {
    int next = (q_head + 1) % EVENT_CAP;
    if (next == q_tail) return;
    queue[q_head] = ev;
    q_head = next;
}

void on_mouse_irq() {
    uint8_t st = inb(STATUS);
    if (!(st & 0x20)) return;  // not auxiliary mouse data
    uint8_t byte = inb(DATA);

    if (cycle == 0 && !(byte & 0x08)) return;  // sync: bit 3 must be 1 in byte 0
    packet[cycle++] = byte;
    if (cycle < 3) return;
    cycle = 0;

    if (packet[0] & 0xC0) return;  // overflow bits set: discard bad packet

    int dx = static_cast<int>(static_cast<int8_t>(packet[1])) * speed;
    int dy = static_cast<int>(static_cast<int8_t>(packet[2])) * speed;

    int nx = cur_x + dx;
    int ny = cur_y - dy;  // PS/2 Y is upward; screen Y is downward
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;
    if (nx >= max_w) nx = max_w - 1;
    if (ny >= max_h) ny = max_h - 1;

    uint8_t btns = packet[0] & 0x07;
    uint8_t changed = btns ^ cur_buttons;
    cur_x = nx;
    cur_y = ny;
    cur_buttons = btns;

    push_event({nx, ny, btns, static_cast<uint8_t>(changed & btns),
                static_cast<uint8_t>(changed & ~btns)});
}
}  // namespace

void mouse_init(int screen_w, int screen_h) {
    mouse_set_bounds(screen_w, screen_h);
    wait_write();
    outb(STATUS, 0xA8);  // enable auxiliary PS/2 device

    wait_write();
    outb(STATUS, 0x20);  // read controller command byte
    uint8_t cfg = static_cast<uint8_t>((read_data() | 2) & ~0x20u);  // enable IRQ 12 + mouse clock
    wait_write();
    outb(STATUS, 0x60);
    wait_write();
    outb(DATA, cfg);

    write_mouse(0xF6);  // set defaults
    read_data();
    write_mouse(0xF4);  // enable data reporting
    read_data();

    irq_install(12, on_mouse_irq);
}

void mouse_set_bounds(int screen_w, int screen_h) {
    InterruptLock lock;
    max_w = screen_w > 0 ? screen_w : 1024;
    max_h = screen_h > 0 ? screen_h : 768;
    cur_x = max_w / 2;
    cur_y = max_h / 2;
}

void mouse_set_speed(int scale_1_to_3) {
    if (scale_1_to_3 < 1) scale_1_to_3 = 1;
    if (scale_1_to_3 > 3) scale_1_to_3 = 3;
    speed = scale_1_to_3;
}

int mouse_speed() { return speed; }

MouseState mouse_state() {
    InterruptLock lock;
    return {cur_x, cur_y, (cur_buttons & 1) != 0, (cur_buttons & 2) != 0, (cur_buttons & 4) != 0};
}

bool mouse_poll(MouseEvent* out) {
    InterruptLock lock;
    if (q_head == q_tail) return false;
    *out = queue[q_tail];
    q_tail = (q_tail + 1) % EVENT_CAP;
    return true;
}
