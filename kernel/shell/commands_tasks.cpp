// Task commands, and the small demo programs they start.
#include "asmlib.h"
#include "console.h"
#include "parse.h"
#include "shell.h"
#include "task.h"
#include "timer.h"
#include "vga.h"

namespace {
// --- Demo programs ---------------------------------------------------------------
// Each running program owns 10 columns at the right end of the top screen line.
// Task 1 is at the far right.
constexpr int FIELD_WIDTH = 10;

void show(const char* text) { vga_write_at(0, 80 - FIELD_WIDTH * task_current() + 1, text); }

void put_digits(char* out, uint32_t value, int count) {
    while (count-- > 0) {
        out[count] = static_cast<char>('0' + value % 10);
        value /= 10;
    }
}

// Sleeps most of the time, so it uses almost no CPU.
void clock_program() {
    char text[] = "00:00:00";
    for (;;) {
        uint32_t seconds = timer_seconds();
        put_digits(text, seconds / 3600, 2);
        put_digits(text + 3, seconds / 60 % 60, 2);
        put_digits(text + 6, seconds % 60, 2);
        show(text);
        task_sleep(TIMER_HZ / 10);
    }
}

// Never sleeps and never gives up the CPU. The shell still responds, which
// proves that the timer interrupt takes the CPU away.
void counter_program() {
    char text[] = "00000000";
    for (uint32_t count = 0;; count++) {
        if (count % 4096) continue;
        put_digits(text, count / 4096, 8);
        show(text);
    }
}

// Ends by returning, unlike the other two.
void countdown_program() {
    for (int i = 3; i > 0; i--) {
        kprintf("\ncountdown: %d\n", i);
        task_sleep(TIMER_HZ);
    }
    kprintf("\ncountdown: finished\n");
}

struct Program {
    const char* name;
    void (*entry)();
};
const Program programs[] = {
    {"clock", clock_program},
    {"counter", counter_program},
    {"countdown", countdown_program},
};

// --- Commands --------------------------------------------------------------------
const char* state_name(TaskState state) {
    switch (state) {
        case TaskState::Ready: return "ready";
        case TaskState::Sleeping: return "sleeping";
        case TaskState::Finished: return "finished";
        case TaskState::Free: break;
    }
    return "free";
}

void cmd_ps(const Args&) {
    kprintf("ID  NAME       STATE     TICKS\n");
    for (int id = 0; id < MAX_TASKS; id++) {
        const Task* task = task_slot(id);
        if (!task) continue;
        const char* state = id == task_current() ? "running" : state_name(task->state);
        kprintf("%2d  %-9s  %-8s  %u\n", id, task->name, state, task->ticks_used);
    }
}

void cmd_start(const Args& args) {
    for (const Program& program : programs) {
        if (strcmp(program.name, args.values[1]) != 0) continue;
        int id = task_start(program.name, program.entry);
        if (id < 0) kprintf("Cannot start: too many tasks (limit %d) or out of memory\n", MAX_TASKS);
        else kprintf("Started %s as task %d\n", program.name, id);
        return;
    }
    kprintf("Unknown program: %s (try clock, counter or countdown)\n", args.values[1]);
}

void cmd_kill(const Args& args) {
    int id;
    if (!parse_i32(args.values[1], id)) {
        kprintf("Not a task id. Type 'ps' to list them.\n");
        return;
    }
    switch (task_kill(id)) {
        case KillStatus::Ok: kprintf("Task %d stopped\n", id); break;
        case KillStatus::NotFound: kprintf("No task with id %d\n", id); break;
        case KillStatus::IsShell: kprintf("The shell cannot be stopped\n"); break;
    }
}

const Command commands[] = {
    {"ps", "ps", "List tasks and the timer ticks each has used", 0, cmd_ps},
    {"start", "start <clock|counter|countdown>", "Run a demo program in the background", 1, cmd_start},
    {"kill", "kill <id>", "Stop a background task", 1, cmd_kill},
};
}  // namespace

const CommandGroup task_commands = {"Tasks", commands, sizeof(commands) / sizeof(commands[0])};
