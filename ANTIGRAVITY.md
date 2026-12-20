# TriOS: Guide for Claude / Cloud Code

32-bit x86 Virtual Desktop Operating System & Kernel for a COAL semester project. NASM x86 Assembly at the boot/CPU/syscall hardware boundary and freestanding C++17 on top. Supported platform: QEMU (`qemu-system-i386`).

## Mandatory Design Rule
- **USE [design.md](design.md) ONLY as the single source of truth for ALL UI, theme, color, typography, icon, layout, window, taskbar, and app design decisions.**
- Never invent custom hex colors, parallel widget helpers, custom fonts, or unaligned layouts outside [design.md](design.md) and [kernel/gui/ui.h](kernel/gui/ui.h).
- Always read [context.md](context.md), [architecture.md](architecture.md), and [HANDOFF.md](HANDOFF.md) before modifying kernel/GUI code, and check [ai_assistant.md](ai_assistant.md) when working on the **Alex** voice assistant.

## Commands
- Build `make` | run Desktop GUI `make run` | test headless `make test` (`43/43` QEMU + QMP checks) | debug `make debug` | clean `make clean`
- On Windows PowerShell, invoke MSYS2 UCRT64 + `/usr/bin`:
  ```powershell
  & "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'
  ```
- In MSYS2 UCRT64 or Linux/WSL: `make`, `make run`, `make test`, `make debug`, `make clean`.
- Do not compile the kernel with MSYS2 `g++`: it targets Windows PE. Use `clang++ --target=i686-elf`.

## Layout
- `boot/` — two-stage BIOS bootloader (`stage1.asm`, `stage2.asm`)
- `asmlib/` — Assembly cdecl math, string, memory, and CPU routines
- `kernel/arch/` — entry, GDT/TSS, IDT, PIC, paging (`paging.asm`), port I/O, context switch, `INT 0x80` syscalls, panic & `__stack_chk_fail`
- `kernel/mm/` — first-fit heap, 4 KB PMM bitmap, 2-level 32-bit VMM (`CR0.PG`)
- `kernel/drivers/` — VGA text, COM1 serial, 100 Hz PIT, PS/2 kbd/mouse (IRQ 1/12), Bochs VBE `1024x768x32` FB, CMOS RTC, PCI, PC Speaker, ATA PIO, Intel `e1000` NIC
- `kernel/fs/` — persistent hierarchical `TRFS v2` filesystem (LBA `1024+`, folders, UID + hex ACLs, `mtime`)
- `kernel/security/` — FIPS `SHA-256`, `HMAC`, `PBKDF2`, SHA-256/`RDTSC` CSPRNG, auth/lock/throttling, admin-restricted `system/audit.log`
- `kernel/net/` — Ethernet, ARP, IPv4, ICMP, DHCP, UDP, DNS, TCP HTTP/1.x client
- `kernel/task/` — 100 Hz preemptive round-robin scheduler (max 8 tasks), Blocked state + counting semaphores (`sem.cpp`), producer-consumer demo (`prodcons.cpp`) & per-process `CR3` `ELF32` loader
- `kernel/gui/` — `font.cpp`, `gfx.cpp`, `ui.h`, `apps_user.cpp`, `apps_sys.cpp`, `desktop.cpp` (governed strictly by `design.md`)
- `kernel/shell/` — dual-mode CLI shell & 6 command groups (`desktop`, `sectest`, `net`, `ping`, `exec`, `sem`, `sched`, etc.)
- `tests/run_tests.py` — automated QEMU + QMP keyboard/mouse/screendump suite (`43/43`)

## Rules for Code
- Assembly called from C++ uses **32-bit cdecl**: args on stack right-to-left, return in `eax` (64-bit in `edx:eax`), preserve `ebx esi edi ebp`, caller cleans stack; declare `extern "C"`.
- No C++ standard library, exceptions, RTTI, floating point, SSE (`-mgeneral-regs-only`), or 64-bit `/` / `%` (no `libgcc`).
- Kernel builds with `-fstack-protector-strong`; every Ring-3 function inside `.user_text` **must** keep `[[gnu::no_stack_protector]]` so it does not read Ring-0 `__stack_chk_guard`.
- Wrap shared state mutations in `InterruptLock lock;` (`cpu.h`): PIT IRQ 0 preempts every 10 ms. Acknowledge PIC EOI before calling `task_on_tick()`.
- Keep `build/kernel.bin` under `MAX_KERNEL_BYTES` (`458,752` B) and keep `Makefile` paths relative.
- Validate all Ring-3 pointers via `vmm_is_user_accessible()` and use `FS_MODE_*` hex constants (`0x60`/`0x64`/`0x66`), never C octal.
- Emit `"desktop: fb ready\n"` only **after** the first full `render_all(); fb_present();`.
- Comment the *why*, especially in Assembly — students explain it in viva (`docs/viva.md`).

## Rules for Git
- `main` always builds cleanly (`0` warnings) and passes all `make test` checks. Work on `feat/*`, `fix/*`, or `docs/*` and merge once CI passes. Never force-push.
- Never add AI attribution: no `Co-Authored-By` trailer and no "Generated with" line.
- Update [HANDOFF.md](HANDOFF.md), [plan.md](plan.md), [design.md](design.md), and [docs/current-state.md](docs/current-state.md) whenever architecture, design tokens, or features change.
