// Producer-consumer demo. A task can be killed at any point, so each step is
// recorded (under InterruptLock, together with the change it describes) and
// the kill hook hands back the permits the task held. The other side then
// never waits forever for a mutex or slot that nobody will give back.
#include "prodcons.h"
#include "cpu.h"

ProdCons prodcons;

namespace {
ProdCons& pc = prodcons;

void setup() {
    InterruptLock lock;
    if (!pc.ready) {
        sem_init(pc.empty, "empty", PC_SLOTS);
        sem_init(pc.full, "full", 0);
        sem_init(pc.mutex, "mutex", 1);
        pc.ready = true;
    }
    pc.step[task_current()] = PcStep::Idle;
}

// Setting the step and calling sem_wait in one locked block means: if the task
// is not Blocked, it holds the permit (it may be Ready after a wake-up, not yet run).
void wait_step(PcStep step, Semaphore& sem) {
    InterruptLock lock;
    pc.step[task_current()] = step;
    sem_wait(sem);
}

// mine: the permit this side takes first (empty for the producer); theirs: the one it gives.
void give_back(int id, Semaphore& mine, Semaphore& theirs) {
    bool blocked = task_slot(id)->state == TaskState::Blocked;
    switch (pc.step[id]) {
        case PcStep::Idle: break;
        case PcStep::WaitSlot:
            if (!blocked) sem_signal(mine);  // reserved a slot/item but did not touch the buffer
            break;
        case PcStep::WaitMutex:
            if (!blocked) sem_signal(pc.mutex);
            sem_signal(mine);
            break;
        case PcStep::Moved:  // the buffer changed: finish the hand-over
            sem_signal(pc.mutex);
            sem_signal(theirs);
            break;
    }
    pc.step[id] = PcStep::Idle;
}

void producer_killed(int id) { give_back(id, pc.empty, pc.full); }
void consumer_killed(int id) { give_back(id, pc.full, pc.empty); }
}  // namespace

void prodcons_snapshot(ProdConsView& view) {
    InterruptLock lock;
    view.pc = prodcons;
    const Semaphore* sems[3] = {&prodcons.empty, &prodcons.full, &prodcons.mutex};
    for (int i = 0; i < 3; i++) view.n_waiting[i] = sem_waiters(*sems[i], view.waiting[i], MAX_TASKS);
    view.n_role[0] = view.n_role[1] = 0;
    for (int id = 0; id < MAX_TASKS; id++) {
        const Task* task = task_slot(id);
        view.state[id] = task ? task->state : TaskState::Free;
        if (!task) continue;
        if (task->entry == producer_program) view.role[0][view.n_role[0]++] = id;
        else if (task->entry == consumer_program) view.role[1][view.n_role[1]++] = id;
    }
}

bool prodcons_slot_used(const ProdCons& pc, int slot) {
    return (slot - pc.out + PC_SLOTS) % PC_SLOTS < pc.count;  // slots out .. out+count-1 hold items
}

void producer_program() {
    setup();
    task_set_on_kill(producer_killed);
    for (;;) {
        wait_step(PcStep::WaitSlot, pc.empty);
        wait_step(PcStep::WaitMutex, pc.mutex);
        {
            // The mutex already keeps the consumer out; the lock keeps step and buffer in sync for a kill.
            InterruptLock lock;
            pc.buffer[pc.in] = static_cast<int>(++pc.produced);
            pc.in = (pc.in + 1) % PC_SLOTS;
            pc.count++;
            pc.step[task_current()] = PcStep::Moved;
        }
        {
            InterruptLock lock;
            sem_signal(pc.mutex);
            sem_signal(pc.full);
            pc.step[task_current()] = PcStep::Idle;
        }
        task_sleep(PRODUCER_SLEEP);
    }
}

void consumer_program() {
    setup();
    task_set_on_kill(consumer_killed);
    for (;;) {
        wait_step(PcStep::WaitSlot, pc.full);
        wait_step(PcStep::WaitMutex, pc.mutex);
        {
            InterruptLock lock;
            int item = pc.buffer[pc.out];
            pc.out = (pc.out + 1) % PC_SLOTS;
            pc.count--;
            if (item != static_cast<int>(++pc.consumed)) pc.order_errors++;
            pc.step[task_current()] = PcStep::Moved;
        }
        {
            InterruptLock lock;
            sem_signal(pc.mutex);
            sem_signal(pc.empty);
            pc.step[task_current()] = PcStep::Idle;
        }
        task_sleep(CONSUMER_SLEEP);
    }
}
