// Task commands, and the small demo programs they start.
#include "asmlib.h"
#include "console.h"
#include "cpu.h"
#include "elf.h"
#include "parse.h"
#include "prodcons.h"
#include "ramfs.h"
#include "sem.h"
#include "shell.h"
#include "syscall.h"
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

// Ring-3 user-mode helpers placed in .user_text (mapped PAGE_USER read-only; no_stack_protector avoids reading Ring-0 __stack_chk_guard).
[[gnu::section(".user_text"), gnu::noinline, gnu::no_stack_protector]]
uint32_t user_sys3(uint32_t num, uint32_t a1, uint32_t a2) {
    uint32_t ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2) : "memory");
    return ret;
}

[[gnu::section(".user_text"), gnu::no_stack_protector]]
void userdemo_program() {
    char msg[24];
    msg[0] = '\n'; msg[1] = 'u'; msg[2] = 's'; msg[3] = 'e'; msg[4] = 'r';
    msg[5] = ' '; msg[6] = 'r'; msg[7] = 'i'; msg[8] = 'n'; msg[9] = 'g';
    msg[10] = '3'; msg[11] = ' '; msg[12] = 'p'; msg[13] = 'i'; msg[14] = 'd';
    msg[15] = '=';
    uint32_t pid = user_sys3(SYS_GETPID, 0, 0);
    msg[16] = static_cast<char>('0' + (pid % 10));
    msg[17] = '\n';
    user_sys3(SYS_WRITE, reinterpret_cast<uint32_t>(msg), 18);
    user_sys3(SYS_EXIT, 0, 0);
}

// Attempts an illegal write to kernel memory from Ring 3 to prove isolation.
[[gnu::section(".user_text"), gnu::no_stack_protector]]
void userfault_program() {
    volatile uint32_t* kernel_mem = reinterpret_cast<volatile uint32_t*>(0x00100000);
    *kernel_mem = 0xDEADBEEF;
    user_sys3(SYS_EXIT, 0, 0);
}

struct Program {
    const char* name;
    void (*entry)();
    bool user_mode;
};
const Program programs[] = {
    {"clock", clock_program, false},
    {"counter", counter_program, false},
    {"countdown", countdown_program, false},
    {"producer", producer_program, false},
    {"consumer", consumer_program, false},
    {"userdemo", userdemo_program, true},
    {"userfault", userfault_program, true},
};

// --- Commands --------------------------------------------------------------------
const char* state_name(TaskState state) {
    switch (state) {
        case TaskState::Ready: return "ready";
        case TaskState::Sleeping: return "sleeping";
        case TaskState::Finished: return "finished";
        case TaskState::Blocked: return "blocked";
        case TaskState::Free: break;
    }
    return "free";
}

void cmd_ps(const Args&) {
    InterruptLock lock;
    kprintf("ID  NAME       STATE     TICKS  RING PRI\n");
    for (int id = 0; id < MAX_TASKS; id++) {
        const Task* task = task_slot(id);
        if (!task) continue;
        const char* state = id == task_current() ? "running" : state_name(task->state);
        kprintf("%2d  %-9s  %-8s  %-5u  %d    %d\n", id, task->name, state,
                task->ticks_used, task->user_mode ? 3 : 0, task->priority ? task->priority : 1);
    }
}

void print_role(const char* role, void (*entry)(), void (*const entries[])(), const TaskState states[]) {
    kprintf("%s:", role);
    const char* sep = " ";
    for (int id = 0; id < MAX_TASKS; id++) {
        if (entries[id] != entry) continue;
        kprintf("%stask %d (%s)", sep, id, state_name(states[id]));
        sep = ", ";
    }
    if (sep[0] == ' ') kprintf(" not running");
}

void cmd_sem(const Args&) {
    // Copy everything with interrupts off, so the numbers belong to one moment; print afterwards.
    ProdCons pc;
    int waiting[3][MAX_TASKS], n_waiting[3];
    void (*entries[MAX_TASKS])();
    TaskState states[MAX_TASKS];
    {
        InterruptLock lock;
        pc = prodcons;
        const Semaphore* sems[3] = {&prodcons.empty, &prodcons.full, &prodcons.mutex};
        for (int i = 0; i < 3; i++) n_waiting[i] = sem_waiters(*sems[i], waiting[i], MAX_TASKS);
        for (int id = 0; id < MAX_TASKS; id++) {
            const Task* task = task_slot(id);
            entries[id] = task ? task->entry : nullptr;
            states[id] = task ? task->state : TaskState::Free;
        }
    }
    if (!pc.ready) {
        kprintf("Producer-consumer demo not started. Run: start producer, start consumer\n");
        return;
    }

    kprintf("Buffer: ");
    for (int i = 0; i < PC_SLOTS; i++) {
        bool used = (i - pc.out + PC_SLOTS) % PC_SLOTS < pc.count;  // slots out .. out+count-1 hold items
        if (used) kprintf("[%d]", pc.buffer[i]);
        else kprintf("[ ]");
    }
    kprintf("   %d/%d items\n", pc.count, PC_SLOTS);

    kprintf("Semaphore  value  waiting\n");
    const Semaphore* sems[3] = {&pc.empty, &pc.full, &pc.mutex};
    for (int i = 0; i < 3; i++) {
        kprintf("%-10s %-6d", sems[i]->name, sems[i]->value);
        if (n_waiting[i] == 0) kprintf(" -");
        for (int j = 0; j < n_waiting[i]; j++) kprintf(" %d", waiting[i][j]);
        kprintf("\n");
    }
    kprintf("Produced: %u   Consumed: %u   Order errors: %u\n", pc.produced, pc.consumed, pc.order_errors);
    print_role("Producer", producer_program, entries, states);
    kprintf("   ");
    print_role("Consumer", consumer_program, entries, states);
    kprintf("\n");
}

void cmd_start(const Args& args) {
    for (const Program& program : programs) {
        if (strcmp(program.name, args.values[1]) != 0) continue;
        int id = program.user_mode ? task_start_user(program.name, program.entry)
                                   : task_start(program.name, program.entry);
        if (id < 0) kprintf("Cannot start: too many tasks (limit %d) or out of memory\n", MAX_TASKS);
        else kprintf("Started %s as task %d\n", program.name, id);
        return;
    }
    kprintf("Unknown program: %s (try clock, counter, countdown, producer, consumer, userdemo or userfault)\n", args.values[1]);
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

void cmd_nice(const Args& args) {
    int id, pri;
    if (!parse_i32(args.values[1], id) || !parse_i32(args.values[2], pri)) {
        kprintf("Usage: nice <id> <1-4>\n");
        return;
    }
    if (task_set_priority(id, static_cast<uint8_t>(pri))) kprintf("Task %d priority %d (%d ticks per turn)\n", id, pri, pri);
    else kprintf("No task %d, or priority outside 1..4\n", id);
}

void cmd_mkelf(const Args& args) {
    static const uint8_t sample_elf[119] = {
        // Elf32_Ehdr (52 bytes)
        0x7F, 'E', 'L', 'F', 1, 1, 1, 0,  0, 0, 0, 0, 0, 0, 0, 0,
        2, 0, 3, 0,  1, 0, 0, 0,
        0x54, 0x00, 0x00, 0x50,  // e_entry = 0x50000054
        0x34, 0x00, 0x00, 0x00,  // e_phoff = 52
        0, 0, 0, 0,  0, 0, 0, 0,
        52, 0, 32, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        // Elf32_Phdr (32 bytes)
        1, 0, 0, 0,              // p_type = PT_LOAD
        0, 0, 0, 0,              // p_offset = 0
        0x00, 0x00, 0x00, 0x50,  // p_vaddr = 0x50000000
        0x00, 0x00, 0x00, 0x50,  // p_paddr
        119, 0, 0, 0,            // p_filesz = 119
        119, 0, 0, 0,            // p_memsz = 119
        5, 0, 0, 0,              // p_flags = PF_R | PF_X
        0x00, 0x10, 0x00, 0x00,  // p_align = 4096
        // Ring-3 machine code at 0x50000054 (26 bytes) + message (9 bytes)
        0xB8, 0x01, 0x00, 0x00, 0x00,              // mov eax, SYS_WRITE
        0xBB, 0x6E, 0x00, 0x00, 0x50,              // mov ebx, 0x5000006E
        0xB9, 0x09, 0x00, 0x00, 0x00,              // mov ecx, 9
        0xCD, 0x80,                                // int 0x80
        0xB8, 0x03, 0x00, 0x00, 0x00,              // mov eax, SYS_EXIT
        0xCD, 0x80,                                // int 0x80
        0xEB, 0xFE,                                // jmp $
        'E', 'L', 'F', '3', '2', ' ', 'O', 'K', '\n',
    };
    FsStatus st = fs_write(args.values[1], reinterpret_cast<const char*>(sample_elf), sizeof(sample_elf));
    if (st != FsStatus::Ok) kprintf("%s: %s\n", args.values[1], fs_message(st));
}

void cmd_exec(const Args& args) {
    int id = -1;
    ElfStatus st = elf_exec(args.values[1], &id);
    if (st != ElfStatus::Ok) kprintf("%s: %s\n", args.values[1], elf_message(st));
    else kprintf("Executed %s as task %d\n", args.values[1], id);
}

// --- Semaphore self-test ---------------------------------------------------------
Semaphore test_sem;
int woke[MAX_TASKS];  // helper ids in the order they got past sem_wait
int woke_count;

void sem_waiter() {
    sem_wait(test_sem);
    InterruptLock lock;
    woke[woke_count++] = task_current();
}

TaskState state_of(int id) {
    const Task* task = task_slot(id);
    return task ? task->state : TaskState::Free;
}

// The shell may not block, so it halts until the next interrupt and looks again (1 s limit).
bool wait_state(int id, TaskState want) {
    uint32_t until = timer_ticks() + TIMER_HZ;
    while (state_of(id) != want) {
        if (static_cast<int32_t>(timer_ticks() - until) >= 0) return false;
        cpu_wait();
    }
    return true;
}

bool report(const char* check, bool ok) {
    kprintf("  %-42s %s\n", check, ok ? "ok" : "FAIL");
    return ok;
}

void cmd_semtest(const Args&) {
    bool all = true;
    sem_init(test_sem, "test", 0);
    woke_count = 0;

    // Start the helpers one at a time so the queue order is known.
    int a = task_start("semwait", sem_waiter);
    bool blocked = a >= 0 && wait_state(a, TaskState::Blocked);
    int b = task_start("semwait", sem_waiter);
    blocked = blocked && b >= 0 && wait_state(b, TaskState::Blocked);
    all &= report("value 0: waiters block", blocked && test_sem.value == 0 && test_sem.count == 2);

    sem_signal(test_sem);
    all &= report("signal wakes the first waiter (FIFO)", wait_state(a, TaskState::Finished) &&
                  state_of(b) == TaskState::Blocked && woke_count == 1 && woke[0] == a && test_sem.value == 0);

    sem_signal(test_sem);
    all &= report("signal wakes the second waiter", wait_state(b, TaskState::Finished) &&
                  woke_count == 2 && woke[1] == b && test_sem.value == 0);

    int c = task_start("semwait", sem_waiter);
    bool queued = c >= 0 && wait_state(c, TaskState::Blocked);
    task_kill(c);
    sem_signal(test_sem);
    all &= report("killed waiter is skipped", queued && test_sem.value == 1 && test_sem.count == 0);

    Semaphore two;
    sem_init(two, "two", 2);
    sem_wait(two);
    sem_wait(two);
    all &= report("value 2: two waits pass without blocking", two.value == 0 && two.count == 0);

    task_kill(a);
    task_kill(b);
    kprintf(all ? "semtest: all passed\n" : "semtest: FAILED\n");
}

const Command commands[] = {
    {"ps", "ps", "List tasks and the timer ticks each has used", 0, cmd_ps},
    {"sem", "sem", "Show the producer-consumer buffer and semaphores", 0, cmd_sem},
    {"start", "start <clock|counter|countdown|producer|consumer|userdemo|userfault>", "Run a demo program in the background", 1, cmd_start},
    {"exec", "exec <file>", "Load and run an i386 ELF32 executable in Ring 3", 1, cmd_exec},
    {"mkelf", "mkelf <file>", "Create a sample Ring-3 ELF32 executable file", 1, cmd_mkelf},
    {"kill", "kill <id>", "Stop a background task", 1, cmd_kill},
    {"nice", "nice <id> <1-4>", "Set a task's priority (timer ticks per turn)", 2, cmd_nice},
    {"semtest", "semtest", "Self-test for counting semaphores", 0, cmd_semtest},
};
}  // namespace

const CommandGroup task_commands = {"Tasks", commands, sizeof(commands) / sizeof(commands[0])};
