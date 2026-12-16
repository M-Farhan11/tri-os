// Round-robin scheduler. The context switch itself is kernel/arch/switch.asm.
#include "task.h"
#include "cpu.h"
#include "heap.h"
#include "panic.h"
#include "timer.h"

extern "C" void task_switch(uint32_t* old_esp, uint32_t new_esp);

namespace {
constexpr uint32_t STACK_BYTES = 4096;
constexpr uint32_t STACK_WORDS = STACK_BYTES / 4;
constexpr uint32_t STACK_GUARD = 0x4B415453;  // the bytes "STAK"

Task tasks[MAX_TASKS];  // the index is the task id
int current;

bool can_run(Task& task) {
    if (task.state == TaskState::Sleeping) {
        // Compare the difference, so this still works when the counter wraps.
        if (static_cast<int32_t>(timer_ticks() - task.wake_tick) < 0) return false;
        task.state = TaskState::Ready;
    }
    return task.state == TaskState::Ready;
}

// Switches to the next task that can run, if there is one. Interrupts must be
// off. Returns when the calling task gets its next turn.
void schedule() {
    Task& old = tasks[current];
    if (old.stack && old.stack[0] != STACK_GUARD) panic("Task stack overflow");

    for (int i = 1; i < MAX_TASKS; i++) {
        int next = (current + i) % MAX_TASKS;
        if (!can_run(tasks[next])) continue;
        current = next;
        task_switch(&old.esp, tasks[next].esp);
        return;
    }
}

// Every new task begins here: task_start puts this address on its stack.
void task_begin() {
    // The first switch to a task often comes from inside the timer interrupt,
    // where interrupts are off. There is no IRETD to turn them on again.
    cpu_enable_interrupts();
    tasks[current].entry();

    // A task cannot free the stack it is standing on, so it stays in the table
    // as Finished until it is killed or its slot is needed.
    cpu_disable_interrupts();
    tasks[current].state = TaskState::Finished;
    schedule();
    panic("A finished task was resumed");
}

void release(Task& task) {
    kfree(task.stack);
    task = {};
}
}  // namespace

void task_init() {
    // No stack to prepare: the shell keeps using the one from entry.asm.
    tasks[0].name = "shell";
    tasks[0].state = TaskState::Ready;
}

int task_start(const char* name, void (*entry)()) {
    InterruptLock lock;
    int id = -1;
    for (int i = 1; i < MAX_TASKS && id < 0; i++) {
        if (tasks[i].state == TaskState::Free) id = i;
    }
    for (int i = 1; i < MAX_TASKS && id < 0; i++) {
        if (tasks[i].state == TaskState::Finished) id = i;
    }
    if (id < 0) return -1;

    Task& task = tasks[id];
    release(task);
    uint32_t* stack = static_cast<uint32_t*>(kmalloc(STACK_BYTES));
    if (!stack) return -1;
    stack[0] = STACK_GUARD;  // the stack grows down towards this word

    // Make the stack look as if the task had called task_switch before.
    uint32_t* top = stack + STACK_WORDS;
    *--top = 0;                                        // return address of task_begin, never used
    *--top = reinterpret_cast<uint32_t>(task_begin);   // where RET in task_switch goes
    for (int i = 0; i < 4; i++) *--top = 0;            // ebx esi edi ebp

    task.name = name;
    task.stack = stack;
    task.esp = reinterpret_cast<uint32_t>(top);
    task.entry = entry;
    task.state = TaskState::Ready;
    return id;
}

KillStatus task_kill(int id) {
    InterruptLock lock;
    if (!task_slot(id)) return KillStatus::NotFound;
    if (id == 0) return KillStatus::IsShell;
    // Only the shell calls this, so the victim is not running and its stack is
    // not in use. It cannot hold half-changed data either: it is never switched
    // out inside an InterruptLock.
    release(tasks[id]);
    return KillStatus::Ok;
}

void task_sleep(uint32_t ticks) {
    InterruptLock lock;
    tasks[current].wake_tick = timer_ticks() + ticks;
    tasks[current].state = TaskState::Sleeping;
    schedule();
}

int task_current() { return current; }

const Task* task_slot(int id) {
    if (id < 0 || id >= MAX_TASKS || tasks[id].state == TaskState::Free) return nullptr;
    return &tasks[id];
}

void task_on_tick() {
    tasks[current].ticks_used++;
    schedule();
}
