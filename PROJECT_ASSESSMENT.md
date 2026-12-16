# TriOS Project Assessment

## 1. Project Overview
- **Project:** TriOS (`v1.1.0`, `kernel/include/version.h`) — a freestanding 32-bit x86 operating system kernel and interactive CLI shell built for Computer Organization and Assembly Language (COAL).
- **Team (`docs/team.md`):** Farhan (`M-Farhan11`, lead / v1.0.0 baseline), Akif (refinement and extensions), Hamza (refinement and extensions).
- **Architecture Summary:** Custom two-stage BIOS real-mode bootloader (`boot/`), Assembly CPU/math/memory/string layer (`asmlib/`, `kernel/arch/`), and freestanding C++17 drivers, heap, RAMFS, preemptive scheduler, and shell (`kernel/`).

## 2. Repository Structure
- `boot/` — `stage1.asm` (512-byte MBR), `stage2.asm` (4 KB real-mode loader & 32-bit switch).
- `asmlib/` — cdecl Assembly routines (`cpu.asm`, `math.asm`, `memory.asm`, `string.asm`).
- `kernel/arch/` — `_start` entry, GDT, IDT/PIC dispatch, port I/O, panic handler, `task_switch`.
- `kernel/drivers/` — VGA text (`0xB8000`), COM1 serial (`0x3F8`), 100 Hz PIT timer, PS/2 US keyboard.
- `kernel/mm/` — First-fit 16-byte aligned heap allocator (`kmalloc`/`kfree`).
- `kernel/fs/` — Flat in-memory filesystem (`ramfs`, 32 files max, 64 KB/file max).
- `kernel/task/` — Round-robin preemptive task scheduler (`MAX_TASKS = 8`).
- `kernel/shell/` — Line editor, history, and 5 command groups (`system`, `asm`, `memory`, `files`, `tasks`).
- `tests/run_tests.py` — End-to-end headless QEMU + QMP test runner.
- `scripts/setup.ps1`, `Makefile`, `.github/workflows/ci.yml` — MSYS2 setup, build, and CI.

## 3. Implemented vs. Pending Features
- **Implemented:** Two-stage BIOS bootloader with splash logo & progress bar; E820 memory detection & A20 gate; 32-bit flat GDT, 48-vector IDT, remapped 8259 PIC, panic dump; VGA/serial/PIT/PS2 drivers; `asmlib`; first-fit heap; RAMFS; preemptive multitasking (`ps`, `start`, `kill`); 22 shell commands with command history and in-line cursor editing.
- **Pending (`docs/roadmap.md`):** Viva preparation document (`.docx`); optional post-v1.0.0 extensions (paging, persistent disk writes, shell pipes/tab completion/editor, bit/base-conversion Assembly commands).
- **Clone Component Status:** No clone component or clone specification exists in the repository.

## 4. Build, Boot, and Emulator Configuration
- **Build:** `make` compiles `.asm` with `nasm`, `.cpp` with `clang++ --target=i686-elf`, links via `ld.lld` (`kernel/linker.ld` at `0x100000`), extracts flat binary via `llvm-objcopy`, and pads `build/trios.img` to 2 MB.
- **Boot & Emulator:** `qemu-system-i386 -drive format=raw,file=build/trios.img -serial stdio` (`make run`), `make test` (headless `-m 64 -no-reboot` + QMP), `make debug` (`-s -S` on port `1234`).

## 5. Key Risks & Improvements Addressed
- Added bounds checking in `vga_write_at()`, `BOOT_MAGIC` check in `heap_init()`, `InterruptLock` in `cmd_ps()`, and bounded `shell_copy()` in shell/file commands.
- Made Stage 2 A20 probing non-destructive, added COM1 LSR polling, clamped progress bar target, hid blinking cursor during splash, and styled Stage 2 errors in red.
- Added in-line cursor editing (`Left`/`Right`/`Home`/`End`/`Delete`) and usable RAM summary at kernel boot.
