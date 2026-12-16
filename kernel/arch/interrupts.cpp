#include "kstat.h"
#include "interrupts.h"
#include "console.h"
#include "cpu.h"
#include "panic.h"
#include "ports.h"
#include "syscall.h"
#include "task.h"

extern "C" const uint32_t interrupt_stubs[48];
extern "C" void interrupt_stub_128();
extern "C" void idt_load(const void* descriptor);

namespace {
constexpr int VECTORS = 256;
constexpr int IRQ_BASE = 32;
constexpr int SYSCALL_VECTOR = 0x80;

constexpr uint16_t PIC1 = 0x20, PIC2 = 0xA0;  // command ports; data is +1
constexpr uint8_t PIC_EOI = 0x20, PIC_READ_ISR = 0x0B;

struct [[gnu::packed]] IdtEntry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t zero;
    uint8_t flags;
    uint16_t offset_high;
};

struct [[gnu::packed]] IdtDescriptor {
    uint16_t limit;
    uint32_t base;
};

IdtEntry idt[VECTORS];
IrqHandler handlers[16];

const char* const exception_names[32] = {
    "Divide error", "Debug", "Non-maskable interrupt", "Breakpoint",
    "Overflow", "Bound range exceeded", "Invalid opcode", "Device not available",
    "Double fault", "Coprocessor segment overrun", "Invalid TSS", "Segment not present",
    "Stack fault", "General protection fault", "Page fault", "Reserved",
    "x87 floating point", "Alignment check", "Machine check", "SIMD floating point",
    "Virtualization", "Control protection", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor injection", "VMM communication", "Security", "Reserved",
};

// At power-on IRQ 0-7 use vectors 8-15, which collide with CPU exceptions.
// Reprogram both controllers to use 32-47 instead.
void pic_remap() {
    outb(PIC1, 0x11);  // ICW1: start initialisation, ICW4 follows
    outb(PIC2, 0x11);
    outb(PIC1 + 1, IRQ_BASE);  // ICW2: first vector
    outb(PIC2 + 1, IRQ_BASE + 8);
    outb(PIC1 + 1, 0x04);  // ICW3: second controller is on line 2
    outb(PIC2 + 1, 0x02);
    outb(PIC1 + 1, 0x01);  // ICW4: 8086 mode
    outb(PIC2 + 1, 0x01);
    outb(PIC1 + 1, 0xFB);  // mask everything except the link to PIC2
    outb(PIC2 + 1, 0xFF);
}

// Electrical noise can raise IRQ 7 or 15 with no real request behind it.
bool is_spurious(int irq) {
    if (irq != 7 && irq != 15) return false;
    uint16_t pic = irq == 7 ? PIC1 : PIC2;
    outb(pic, PIC_READ_ISR);
    if (inb(pic) & 0x80) return false;
    if (irq == 15) outb(PIC1, PIC_EOI);  // PIC1 did see a request from PIC2
    return true;
}
}  // namespace

void interrupts_init() {
    for (int i = 0; i < 48; i++) {
        uint32_t address = interrupt_stubs[i];
        idt[i].offset_low = static_cast<uint16_t>(address & 0xFFFF);
        idt[i].offset_high = static_cast<uint16_t>(address >> 16);
        idt[i].selector = 0x08;  // kernel code segment
        idt[i].zero = 0;
        idt[i].flags = 0x8E;  // present, ring 0, 32-bit interrupt gate
    }
    uint32_t sys_addr = reinterpret_cast<uint32_t>(interrupt_stub_128);
    idt[SYSCALL_VECTOR].offset_low = static_cast<uint16_t>(sys_addr & 0xFFFF);
    idt[SYSCALL_VECTOR].offset_high = static_cast<uint16_t>(sys_addr >> 16);
    idt[SYSCALL_VECTOR].selector = 0x08;
    idt[SYSCALL_VECTOR].zero = 0;
    idt[SYSCALL_VECTOR].flags = 0xEE;  // present, ring 3 callable (DPL=3)

    IdtDescriptor descriptor = {sizeof(idt) - 1, reinterpret_cast<uint32_t>(idt)};
    idt_load(&descriptor);
    pic_remap();
}

void irq_install(int irq, IrqHandler handler) {
    handlers[irq] = handler;
    uint16_t port = irq < 8 ? PIC1 + 1 : PIC2 + 1;
    outb(port, static_cast<uint8_t>(inb(port) & ~(1 << (irq & 7))));
}

// Called by common_stub for every interrupt.
extern "C" void interrupt_dispatch(InterruptFrame* frame) {
    if (frame->vector == SYSCALL_VECTOR) {
        kstats.syscalls++;
        syscall_dispatch(frame);
        return;
    }
    if (frame->vector < IRQ_BASE) {
        if ((frame->cs & 3) == 3) {
            kstats.user_faults++;
            kprintf("\n[user task %d] %s at eip=%08x cr2=%08x (terminated)\n",
                    task_current(), exception_names[frame->vector], frame->eip,
                    frame->vector == 14 ? cpu_read_cr2() : 0u);
            task_exit_current();
        }
        panic(exception_names[frame->vector], frame);
    }

    int irq = static_cast<int>(frame->vector) - IRQ_BASE;
    if (is_spurious(irq)) { kstats.spurious++; return; }
    kstats.irq[irq]++;

    // Tell the controller it may send the next one. This comes before the
    // handler because the timer handler may switch to another task and return
    // much later. Handlers still cannot nest: interrupts stay off until IRETD.
    if (irq >= 8) outb(PIC2, PIC_EOI);
    outb(PIC1, PIC_EOI);
    if (handlers[irq]) handlers[irq]();
}
