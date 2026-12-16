# TriOS Implementation Plan

## 1. Completed Baseline (`v1.1.0` from `origin/main`)
- PR #1–#10 (`v1.0.0`): Stage 1/2 bootloader, `asmlib`, GDT/IDT/PIC/panic, VGA/serial/PIT/PS2 drivers, heap allocator, RAMFS, shell & 19 commands.
- PR #11 (`feat/boot-logo`): Stage 2 ASCII logo, animated progress bar, `test_boot_logo`.
- PR #12 (`feat/multitasking`): Preemptive round-robin multitasking (`kernel/task/task.cpp`, `kernel/arch/switch.asm`), nested `InterruptLock`, `ps`/`start`/`kill`, and 6 multitasking tests.

## 2. Phase 6 — Clone Component Status
- **Repository Inspection Result:** No clone component or external application/OS clone specification exists anywhere in the repository (`README.md`, `docs/*`, `boot/*`, `kernel/*`, `asmlib/*`, `tests/*`).
- No clone implementation was invented or added outside documented requirements.

## 3. Targeted Polish & Hardening Applied Locally (Unpushed)
1. **Stage 2 Bootloader (`boot/stage2.asm`):**
   - Hid cursor during splash and restored cursor before entering protected mode.
   - Added subtitle, bright red `fatal16` styling, `bar_target` clamping, non-destructive `a20_is_on`, and `COM1` LSR polling.
2. **Kernel & Shell Improvements (`kernel/kernel.cpp`, `kernel/include/vga.h`, `kernel/drivers/vga.cpp`, `kernel/include/shell.h`, `kernel/shell/shell.cpp`):**
   - Printed total usable RAM in MB (`E820_USABLE`) at boot while preserving existing `Boot OK` strings.
   - Added `vga_move_cursor(int delta)` and implemented in-line editing (`Left`, `Right`, `Home`, `End`, `Delete`, mid-line insert/backspace) in `read_line()`.
3. **Hardening & Tests (`kernel/mm/heap.cpp`, `kernel/shell/commands_files.cpp`, `kernel/shell/commands_tasks.cpp`, `tests/run_tests.py`, `docs/current-state.md`):**
   - Added bounds checks in `vga_write_at()`, `BOOT_MAGIC` check in `heap_init()`, `InterruptLock` in `cmd_ps()`, and bounded `shell_copy()`.
   - Added `test_line_editing` and usable-RAM check in `test_boot` (`22/22` tests passing).
