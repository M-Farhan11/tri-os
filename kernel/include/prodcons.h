// Producer-consumer demo: a bounded buffer guarded by three semaphores.
// All shared state lives in `prodcons`, so shell commands can read it.
#pragma once
#include <stdint.h>
#include "sem.h"
#include "task.h"
#include "timer.h"

constexpr int PC_SLOTS = 5;
constexpr uint32_t PRODUCER_SLEEP = TIMER_HZ / 5;  // 200 ms between items
constexpr uint32_t CONSUMER_SLEEP = TIMER_HZ / 2;  // 500 ms: slower, so the buffer fills up

// What a task is doing, so a kill can give back exactly what it holds.
enum class PcStep : uint8_t { Idle, WaitSlot, WaitMutex, Moved };

struct ProdCons {
    bool ready;              // set up once; restarting a task keeps everything
    int buffer[PC_SLOTS];
    int in, out, count;      // next slot to fill, next slot to empty, items stored
    uint32_t produced, consumed;
    uint32_t order_errors;   // items consumed out of order (must stay 0)
    Semaphore empty;         // free slots   (starts at PC_SLOTS)
    Semaphore full;          // stored items (starts at 0)
    Semaphore mutex;         // one task inside the buffer at a time (starts at 1)
    PcStep step[MAX_TASKS];  // indexed by task id
};

extern ProdCons prodcons;

void producer_program();  // kernel tasks for `start producer` / `start consumer`
void consumer_program();

// One consistent copy of the demo (taken with interrupts off), for the `sem` command and Task Manager.
struct ProdConsView {
    ProdCons pc;
    int waiting[3][MAX_TASKS];  // live waiters of empty, full, mutex (stale ids skipped)
    int n_waiting[3];
    int role[2][MAX_TASKS];     // task ids running producer_program [0] and consumer_program [1]
    int n_role[2];
    TaskState state[MAX_TASKS];
};

void prodcons_snapshot(ProdConsView& view);
bool prodcons_slot_used(const ProdCons& pc, int slot);  // does buffer[slot] hold an item?
