// Counting semaphores: a task that finds no permit blocks until one is passed
// to it, so waiting uses no CPU. Waiters are woken in FIFO order.
#pragma once
#include <stdint.h>
#include "task.h"

struct Semaphore {
    char name[16];
    int value;                   // free permits
    uint8_t queue[MAX_TASKS];    // waiting task ids, oldest first
    uint32_t since[MAX_TASKS];   // each waiter's start_tick, to spot a reused slot
    int count;                   // entries in queue
};

void sem_init(Semaphore& sem, const char* name, int value);
void sem_wait(Semaphore& sem);    // take a permit, blocking if there is none; not for the shell
void sem_signal(Semaphore& sem);  // pass a permit to the oldest waiter, or keep it; safe with interrupts off
int sem_waiters(const Semaphore& sem, int* ids, int max);  // live waiter ids, oldest first (stale ones skipped)
