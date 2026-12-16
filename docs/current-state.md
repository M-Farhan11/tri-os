# Current state

**Version:** pre-release

## Works
- Repository and documentation
- Build system, automated QEMU tests and GitHub Actions CI
- Bootloader: memory map, A20, kernel loading, protected mode
- C++ kernel with VGA text, serial output and `kprintf`
- Interrupts (IDT, PIC), 100 Hz timer, PS/2 keyboard, panic screen
- Shell with history: `help clear echo about color history uptime reboot halt crash`
- Assembly toolkit: `calc cpuid regs strlen`
- Heap with `kmalloc`/`kfree`, and `mem hexdump memtest`
- RAM file system: `ls cat write append rm`

## Not built yet
- Final documentation (milestone 8) of the [roadmap](roadmap.md)

## Known limits
- The kernel binary may be at most 448 KB (the loader's temporary area)
- US keyboard layout only; numeric keypad digits are ignored
- Shell lines hold at most 127 characters; the cursor cannot move left within a line
