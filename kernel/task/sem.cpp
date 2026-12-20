// Counting semaphores on top of task_block / task_unblock.
#include "sem.h"
#include "cpu.h"
#include "shell.h"

namespace {
// False if the waiter was killed while queued, or its slot now holds another task.
bool still_waiting(const Semaphore& sem, int i) {
    const Task* task = task_slot(sem.queue[i]);
    return task && task->state == TaskState::Blocked && task->start_tick == sem.since[i];
}

void remove_at(Semaphore& sem, int i) {
    for (; i + 1 < sem.count; i++) {
        sem.queue[i] = sem.queue[i + 1];
        sem.since[i] = sem.since[i + 1];
    }
    sem.count--;
}
}  // namespace

void sem_init(Semaphore& sem, const char* name, int value) {
    InterruptLock lock;
    sem = {};
    shell_copy(sem.name, sizeof(sem.name), name);
    sem.value = value;
}

void sem_wait(Semaphore& sem) {
    // Checking the value and blocking is one step: no sem_signal can slip in between and be lost.
    InterruptLock lock;
    if (sem.value > 0) {
        sem.value--;
        return;
    }
    // Drop stale entries first, so the live waiters (at most MAX_TASKS - 1) always fit.
    for (int i = sem.count - 1; i >= 0; i--) {
        if (!still_waiting(sem, i)) remove_at(sem, i);
    }
    int id = task_current();
    sem.queue[sem.count] = static_cast<uint8_t>(id);
    sem.since[sem.count] = task_slot(id)->start_tick;
    sem.count++;
    task_block();  // returns once sem_signal has passed its permit to us
}

void sem_signal(Semaphore& sem) {
    InterruptLock lock;
    while (sem.count > 0) {
        int id = sem.queue[0];
        bool live = still_waiting(sem, 0);
        remove_at(sem, 0);
        if (live) {
            task_unblock(id);  // the permit goes straight to it, so value stays the same
            return;
        }
    }
    sem.value++;
}

int sem_waiters(const Semaphore& sem, int* ids, int max) {
    InterruptLock lock;
    int n = 0;
    for (int i = 0; i < sem.count && n < max; i++) {
        if (still_waiting(sem, i)) ids[n++] = sem.queue[i];
    }
    return n;
}
