# Team

| Member | Role |
|---|---|
| Farhan (M-Farhan11) | Lead: builds the complete first version |
| Akif | Refinement and extensions |
| Hamza | Boot screen and multitasking (see below) |

## Hamza's tasks
Set up first with the [usage guide](usage.md). Do task 1 before task 2: it is
smaller and teaches the boot code.

### Task 1: boot logo and progress bar
**Branch:** `feat/boot-logo`. **Main file:** `boot/stage2.asm`.

Show a text logo at boot with a progress bar below it, for example:
```
 _____     _  ___  ____
|_   _| __(_)/ _ \/ ___|
  | || '__| | | | \___ \
  | || |  | | |_| |___) |
  |_||_|  |_|\___/|____/

  [##########----------]  50%  Loading kernel
```

Good to know:
- Put it in stage 2. Stage 1 has only 512 bytes; stage 2 has 4 KB, and NASM
  stops with an error if it grows past that.
- Use BIOS `INT 10h` before the switch to protected mode. `print16` already prints
  a string. Printing `13` (carriage return) goes back to the line start, so the
  bar can be redrawn in place.
- Advance the bar at real steps: memory map, A20, kernel loaded, protected mode.
  The kernel is small enough to load in one read, so that step cannot move
  smoothly unless `CHUNK_SECTORS` is made smaller.
- Booting is almost instant. `INT 15h` with `AH=86h` waits `CX:DX` microseconds; keep
  the total under about 2 seconds.
- `vga_init` in the kernel clears the screen, so the logo disappears when the
  kernel starts.
- `print16` also writes to the serial port, and `test_boot` looks for
  `TriOS stage 2` there. Keep that text, or update the test.

**Done when:** the logo and bar show on `make run`, the bar reaches 100%, the
prompt still appears, and `make test` passes.

### Task 2: multitasking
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
