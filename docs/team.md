# Team

| Member | Role |
|---|---|
| Farhan (M-Farhan11) | Lead: builds the complete first version |
| Akif | Refinement and extensions |
| Hamza | Refinement and extensions |

## Planned: multitasking
**Branch:** `feat/multitasking`. **New files:** `kernel/task/`, `kernel/arch/switch.asm`.

Run several tasks in turn (round robin), with an Assembly context switch.

Build it in this order, testing each step:
1. A task structure: id, name, state, saved `esp`, and a stack from `kmalloc`.
2. `switch.asm`: push `ebx esi edi ebp`, save `esp`, load the next task's `esp`, pop
   them and `ret`. A new task needs a prepared stack that this code can "return" into.
3. Two tasks that switch by calling `task_yield()` themselves.
4. Switching from the timer interrupt, so tasks need not cooperate.
5. Shell commands `ps` (list tasks) and `kill <id>`, plus a demo background task.

Good to know:
- `interrupt_dispatch` acknowledges the PIC *after* the handler returns. If the
  timer handler switches tasks, that is delayed and the timer stops. Acknowledge
  it before switching.
- A new task first started from inside an interrupt must enable interrupts itself.
- The heap, file system and `kprintf` are not safe if a switch happens halfway
  through. Disable interrupts around them.
- Never free the stack of the task that is running.
- The shell should be a task that `kill` refuses to stop.

**Done when:** a background task runs while the shell still responds, `ps` and `kill`
work, bad ids give an error, new tests cover them, and `make test` passes.

## Suggested areas after v1.0.0
| Area | Good first changes |
|---|---|
| Heap (`kernel/mm/`) | Best-fit search, `krealloc` |
| Assembly toolkit (`asmlib/`) | New math or string routines, each with a shell command |
| Shell (`kernel/shell/`) | New commands, tab completion, colour themes |
| File system (`kernel/fs/`) | Copy and rename commands, larger limits |
| Tests (`tests/`) | More cases for bad input |

## How to contribute
1. `git switch main && git pull`
2. `git switch -c feat/my-change`
3. Make the change, then run `make test`
4. Update `current-state.md` and `roadmap.md`
5. Push, open a pull request, and merge once CI passes
