// Multitasking: several tasks take turns on one CPU (round robin).
//
// The timer interrupt switches tasks 100 times a second, so a task does not have
// to cooperate. Task 0 is the shell. It never sleeps or ends, so there is always
// a task to switch to.
#pragma once
#include <stdint.h>

constexpr int MAX_TASKS = 8;  // the shell included

// Blocked: waiting for an event (e.g. a semaphore). Unlike Sleeping it has no
// wake time; only task_unblock makes it Ready again.
enum class TaskState { Free, Ready, Sleeping, Finished, Blocked };

struct Task {
    char name[24];
    TaskState state;
    uint32_t esp;         // saved stack pointer while the task is not running
    uint32_t* stack;      // kernel stack virtual base (guarded); nullptr for shell
    uint32_t stack_phys;  // backing physical 4 KB frame from PMM
    uint32_t kstack_top;  // top of kernel stack for TSS.esp0
    uint32_t* ustack;     // user stack virtual base (guarded), nullptr for kernel tasks
    uint32_t ustack_phys; // backing physical 4 KB frame for user stack
    uint32_t pd_phys;     // isolated page directory for ELF32 tasks (0 = kernel_directory)
    bool user_mode;
    void (*entry)();
    uint32_t wake_tick;   // when a sleeping task may continue
    uint32_t ticks_used;  // timer ticks that arrived while it was running
    uint8_t priority;     // 1..4 timer ticks per turn (0 = default 1)
    uint8_t slice_left;
    uint8_t parent;       // task id that started it (the shell/desktop is 0)
    uint32_t start_tick;
    void (*on_kill)(int id);  // gives back what the task holds (e.g. a mutex) if it is killed
};

enum class KillStatus { Ok, NotFound, IsShell };

void task_init();                                        // turns the running code into task 0
int task_start(const char* name, void (*entry)());       // kernel task (ring 0)
int task_start_user(const char* name, void (*entry)());  // user task (ring 3)
int task_start_user_elf(const char* name, void (*entry)(), uint32_t pd_phys);
KillStatus task_kill(int id);                            // call from the shell only
void task_sleep(uint32_t ticks);                         // not for the shell
void task_block();                                       // wait until task_unblock; not for the shell
void task_unblock(int id);                               // Blocked -> Ready; safe with interrupts off
void task_set_on_kill(void (*hook)(int id));             // cleanup for the running task, run by task_kill
[[noreturn]] void task_exit_current();                   // terminate the running task
int task_current();
const Task* task_slot(int id);  // nullptr if there is no such task
void task_on_tick();            // called by the timer interrupt
bool task_set_priority(int id, uint8_t priority);  // 1 (low) .. 4 (high)
