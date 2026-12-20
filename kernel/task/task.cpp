// Round-robin scheduler. The context switch itself is kernel/arch/switch.asm.
#include "kstat.h"
#include "task.h"
#include "cpu.h"
#include "elf.h"
#include "panic.h"
#include "pmm.h"
#include "shell.h"
#include "timer.h"
#include "vmm.h"

extern "C" {
void task_switch(uint32_t* old_esp, uint32_t new_esp);
void user_trampoline();
}

namespace {
constexpr uint32_t STACK_BYTES = PAGE_SIZE;
constexpr uint32_t STACK_WORDS = STACK_BYTES / 4;
constexpr uint32_t STACK_GUARD = 0x4B415453;  // the bytes "STAK"
// Virtual slot layout per task: [guard page (unmapped)] [stack page (4 KB)]
constexpr uint32_t STACK_VBASE  = 0xE0000000;
constexpr uint32_t USTACK_VBASE = 0x40000000;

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
        kstats.ctx_switches++;
        tasks[next].slice_left = tasks[next].priority ? tasks[next].priority : 1;
        uint32_t target_pd = tasks[next].pd_phys ? tasks[next].pd_phys : vmm_directory_phys();
        if (cpu_read_cr3() != target_pd) vmm_switch_directory(target_pd);
        if (tasks[next].kstack_top) tss_set_stack(tasks[next].kstack_top);
        task_switch(&old.esp, tasks[next].esp);
        return;
    }
}

// Every new kernel task begins here: task_start puts this address on its stack.
void task_begin() {
    // The first switch to a task often comes from inside the timer interrupt,
    // where interrupts are off. There is no IRETD to turn them on again.
    cpu_enable_interrupts();
    tasks[current].entry();
    task_exit_current();
}

void release(Task& task) {
    if (task.stack) {
        vmm_unmap(reinterpret_cast<uint32_t>(task.stack));
        pmm_free(task.stack_phys);
    }
    if (task.ustack) {
        vmm_unmap(reinterpret_cast<uint32_t>(task.ustack));
        pmm_free(task.ustack_phys);
    }
    if (task.pd_phys) {
        vmm_destroy_user_directory(task.pd_phys, ELF_USER_BASE, ELF_USER_END);
    }
    task = {};
}

int find_slot() {
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TaskState::Free) return i;
    }
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TaskState::Finished) return i;
    }
    return -1;
}
}  // namespace

void task_init() {
    // Pre-allocate page tables for kernel & user task stacks so task_start/kill never leak them.
    vmm_reserve_table(STACK_VBASE, 0);
    vmm_reserve_table(USTACK_VBASE, PAGE_USER);
    // No stack to prepare: the shell keeps using the one from entry.asm.
    shell_copy(tasks[0].name, sizeof(tasks[0].name), "shell");
    tasks[0].state = TaskState::Ready;
}

int task_start(const char* name, void (*entry)()) {
    InterruptLock lock;
    int id = find_slot();
    if (id < 0) return -1;

    Task& task = tasks[id];
    release(task);
    uint32_t phys = pmm_alloc();
    if (!phys) return -1;
    uint32_t stack_vaddr = STACK_VBASE + static_cast<uint32_t>(id) * (2 * PAGE_SIZE) + PAGE_SIZE;
    if (!vmm_map(stack_vaddr, phys, PAGE_PRESENT | PAGE_WRITE)) {
        pmm_free(phys);
        return -1;
    }
    uint32_t* stack = reinterpret_cast<uint32_t*>(stack_vaddr);
    stack[0] = STACK_GUARD;  // the stack grows down towards this word

    // Make the stack look as if the task had called task_switch before.
    uint32_t* top = stack + STACK_WORDS;
    *--top = 0;                                        // return address of task_begin, never used
    *--top = reinterpret_cast<uint32_t>(task_begin);   // where RET in task_switch goes
    for (int i = 0; i < 4; i++) *--top = 0;            // ebx esi edi ebp

    shell_copy(task.name, sizeof(task.name), name);
    task.stack = stack;
    task.stack_phys = phys;
    task.kstack_top = reinterpret_cast<uint32_t>(stack + STACK_WORDS);
    task.esp = reinterpret_cast<uint32_t>(top);
    task.entry = entry;
    task.parent = static_cast<uint8_t>(current);
    task.start_tick = timer_ticks();
    task.priority = 1;
    task.state = TaskState::Ready;
    return id;
}

int task_start_user_elf(const char* name, void (*entry)(), uint32_t pd_phys) {
    InterruptLock lock;
    int id = find_slot();
    if (id < 0) return -1;

    Task& task = tasks[id];
    release(task);

    uint32_t kphys = pmm_alloc();
    uint32_t uphys = pmm_alloc();
    if (!kphys || !uphys) {
        if (kphys) pmm_free(kphys);
        if (uphys) pmm_free(uphys);
        return -1;
    }

    uint32_t kstack_vaddr = STACK_VBASE + static_cast<uint32_t>(id) * (2 * PAGE_SIZE) + PAGE_SIZE;
    uint32_t ustack_vaddr = USTACK_VBASE + static_cast<uint32_t>(id) * (2 * PAGE_SIZE) + PAGE_SIZE;
    if (!vmm_map(kstack_vaddr, kphys, PAGE_PRESENT | PAGE_WRITE) ||
        !vmm_map(ustack_vaddr, uphys, PAGE_PRESENT | PAGE_WRITE | PAGE_USER)) {
        vmm_unmap(kstack_vaddr);
        vmm_unmap(ustack_vaddr);
        pmm_free(kphys);
        pmm_free(uphys);
        return -1;
    }

    uint32_t* kstack = reinterpret_cast<uint32_t*>(kstack_vaddr);
    uint32_t* ustack = reinterpret_cast<uint32_t*>(ustack_vaddr);
    kstack[0] = STACK_GUARD;
    ustack[0] = STACK_GUARD;

    // Build Ring-3 IRETD frame at top of kernel stack, entered via user_trampoline.
    uint32_t* top = kstack + STACK_WORDS;
    *--top = 0x23;                                           // user SS (data selector | RPL 3)
    *--top = ustack_vaddr + STACK_BYTES;                     // user ESP
    *--top = 0x202;                                          // EFLAGS (IF=1)
    *--top = 0x1B;                                           // user CS (code selector | RPL 3)
    *--top = reinterpret_cast<uint32_t>(entry);              // user EIP
    *--top = reinterpret_cast<uint32_t>(user_trampoline);    // RET from task_switch
    for (int i = 0; i < 4; i++) *--top = 0;                  // ebx esi edi ebp

    shell_copy(task.name, sizeof(task.name), name);
    task.stack = kstack;
    task.stack_phys = kphys;
    task.kstack_top = reinterpret_cast<uint32_t>(kstack + STACK_WORDS);
    task.ustack = ustack;
    task.ustack_phys = uphys;
    task.pd_phys = pd_phys;
    task.user_mode = true;
    task.esp = reinterpret_cast<uint32_t>(top);
    task.entry = entry;
    task.parent = static_cast<uint8_t>(current);
    task.start_tick = timer_ticks();
    task.priority = 1;
    task.state = TaskState::Ready;
    return id;
}

int task_start_user(const char* name, void (*entry)()) {
    return task_start_user_elf(name, entry, 0);
}

KillStatus task_kill(int id) {
    InterruptLock lock;
    if (!task_slot(id)) return KillStatus::NotFound;
    if (id == 0) return KillStatus::IsShell;
    // Only the shell calls this, so the victim is not running and its stack is
    // not in use. It cannot hold half-changed data either: it is never switched
    // out inside an InterruptLock.
    // It may still hold a semaphore, though: the hook gives it back while the task's state is readable.
    if (tasks[id].on_kill) tasks[id].on_kill(id);
    release(tasks[id]);
    return KillStatus::Ok;
}

void task_sleep(uint32_t ticks) {
    InterruptLock lock;
    tasks[current].wake_tick = timer_ticks() + ticks;
    tasks[current].state = TaskState::Sleeping;
    schedule();
}

void task_block() {
    // A blocked shell would leave nothing to wake it (and maybe nothing to run).
    if (current == 0) panic("The shell cannot block");
    InterruptLock lock;
    tasks[current].state = TaskState::Blocked;
    schedule();
}

void task_unblock(int id) {
    InterruptLock lock;
    if (id < 0 || id >= MAX_TASKS || tasks[id].state != TaskState::Blocked) return;
    tasks[id].state = TaskState::Ready;
}

void task_set_on_kill(void (*hook)(int id)) {
    InterruptLock lock;
    tasks[current].on_kill = hook;
}

[[noreturn]] void task_exit_current() {
    // A task cannot free the stack it is standing on, so it stays Finished
    // until killed or its slot is reused.
    cpu_disable_interrupts();
    tasks[current].state = TaskState::Finished;
    schedule();
    panic("A finished task was resumed");
}

int task_current() { return current; }

const Task* task_slot(int id) {
    if (id < 0 || id >= MAX_TASKS || tasks[id].state == TaskState::Free) return nullptr;
    return &tasks[id];
}

void task_on_tick() {
    kstats.ticks++;
    // Only the shell (task 0) halts in cpu_wait(). Its idle flag stays set after the scheduler
    // switches away, so a tick is idle only while the shell is still the current task; it then
    // belongs to no task (charging it made the halted shell look 100% busy on an idle machine).
    if (kstats.idle && current == 0) kstats.idle_ticks++;
    else tasks[current].ticks_used++;
    // Priority = time slice: a priority-3 task keeps the CPU for 3 ticks before round robin moves on.
    if (tasks[current].slice_left > 1 && tasks[current].state == TaskState::Ready) {
        tasks[current].slice_left--;
        return;
    }
    schedule();
}

bool task_set_priority(int id, uint8_t priority) {
    if (id < 0 || id >= MAX_TASKS || tasks[id].state == TaskState::Free || priority < 1 || priority > 4) return false;
    InterruptLock lock;
    tasks[id].priority = priority;
    return true;
}
