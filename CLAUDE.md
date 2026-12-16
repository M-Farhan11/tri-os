# TriOS: guide for Claude Code

32-bit x86 CLI kernel for a COAL semester project. NASM Assembly at the bottom,
freestanding C++ on top. Supported platform: QEMU (`qemu-system-i386`).

## Commands
- Build `make` | run `make run` | test `make test` | debug `make debug` | clean `make clean`
- On Windows, tools live in `C:\msys64\ucrt64\bin` and `C:\msys64\usr\bin`. In Git Bash:
  `export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH`
- Do not compile the kernel with MSYS2 `g++`: it targets Windows. Use `clang++ --target=i686-elf`.

## Layout
- `boot/` stage 1 and stage 2 bootloader (16-bit, then 32-bit)
- `kernel/` `arch/` CPU, `drivers/`, `mm/` heap, `fs/` RAM files, `task/` scheduler, `shell/`, `lib/`, `include/`
- `asmlib/` Assembly routines called from C++
- `tests/run_tests.py` drives QEMU and checks serial output

## Rules for code
- Assembly called from C++ uses cdecl: arguments on the stack, result in `eax`
  (64-bit in `edx:eax`), preserve `ebx esi edi ebp`, caller cleans the stack.
- Declare Assembly functions `extern "C"`.
- No standard library, exceptions, RTTI, floating point or SSE.
- No 64-bit `/` or `%` in C++: they need libgcc, which is not linked.
- Wrap changes to shared data in `InterruptLock` (cpu.h): the timer can switch tasks anywhere.
- Interrupt handlers stay short and never allocate memory.
- Comment the *why*, especially in Assembly. Students must explain it in a viva.
- Keep paths in the Makefile relative: the project folder may contain spaces.

## Rules for git
- `main` always builds and passes tests. Work on `feat/*`, `fix/*` or `docs/*`,
  open a PR, merge once CI passes. Never force push.
- Never add AI attribution: no `Co-Authored-By` trailer, no "Generated with" line.
- Update `docs/current-state.md` and `docs/roadmap.md` in every feature PR.
