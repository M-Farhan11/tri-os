# Current state

**Version:** 1.1.0. All planned milestones are complete.

## Works
- Repository and documentation
- Build system, automated QEMU tests and GitHub Actions CI
- Boot screen with logo and progress bar
- Bootloader: memory map, A20, kernel loading, protected mode
- C++ kernel with VGA text, serial output and `kprintf`
- Interrupts (IDT, PIC), 100 Hz timer, PS/2 keyboard, panic screen
- Shell with history: `help clear echo about color history uptime reboot halt crash`
- Assembly toolkit: `calc cpuid regs strlen`
- Heap with `kmalloc`/`kfree`, and `mem hexdump memtest`
- RAM file system: `ls cat write append rm`
- Preemptive multitasking: `ps start kill`, with three demo programs

## Not built yet
- Viva preparation document
- The extension ideas in the [roadmap](roadmap.md)

## Tests
21 automated tests run locally with `make test` and on every pull request.

## Known limits
- The kernel binary may be at most 448 KB (the loader's temporary area)
- Files are lost on reboot; at most 32 files of 64 KB, names up to 23 characters
- At most 8 tasks with 4 KB of stack each; tasks are built into the kernel, not loaded from files
- A background program overwrites the right end of the top screen line
- Runs in ring 0 only, with no memory protection: a bad pointer can damage the kernel
- Tested in QEMU only, not on real hardware
- US keyboard layout only; numeric keypad digits are ignored
- Shell lines hold at most 127 characters; the cursor cannot move left within a line
