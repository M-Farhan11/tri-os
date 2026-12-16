// Multitasking: several tasks take turns on one CPU (round robin).
//
// The timer interrupt switches tasks 100 times a second, so a task does not have
// to cooperate. Task 0 is the shell. It never sleeps or ends, so there is always
// a task to switch to.
#pragma once
#include <stdint.h>

constexpr int MAX_TASKS = 8;  // the shell included

enum class TaskState { Free, Ready, Sleeping, Finished };

struct Task {
    const char* name;
    TaskState state;
    uint32_t esp;         // saved stack pointer while the task is not running
    uint32_t* stack;      // lowest address, from kmalloc; nullptr for the shell
    void (*entry)();
    uint32_t wake_tick;   // when a sleeping task may continue
    uint32_t ticks_used;  // timer ticks that arrived while it was running
};

enum class KillStatus { Ok, NotFound, IsShell };

void task_init();                                   // turns the running code into task 0
int task_start(const char* name, void (*entry)());  // returns the id, or -1 if it fails
KillStatus task_kill(int id);                       // call from the shell only
void task_sleep(uint32_t ticks);                    // not for the shell
int task_current();
const Task* task_slot(int id);  // nullptr if there is no such task
void task_on_tick();            // called by the timer interrupt
