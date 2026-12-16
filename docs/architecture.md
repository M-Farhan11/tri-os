# Architecture

## Layers
```
Shell (C++)            commands, line editing, history
Services (C++)         tasks | heap | RAM file system | kprintf
Drivers (C++)          VGA text | keyboard | timer | serial
CPU layer (ASM + C++)  GDT, IDT, ISR/IRQ stubs, port I/O
Asm toolkit (ASM)      math, strings, memory, CPUID, registers
Bootloader (ASM)       stage 1 (512 bytes), then stage 2
```
A layer only calls the layers below it, with one exception: the timer interrupt calls
the scheduler, because that is what takes the CPU away from a task.

## Source map
| Folder | Responsibility |
|---|---|
| `boot/` | Stage 1 and stage 2 |
| `kernel/arch/` | Entry, GDT, IDT, interrupt stubs, port I/O, panic |
| `kernel/drivers/` | VGA, serial, timer, keyboard |
| `kernel/lib/` | `kprintf`, number parsing |
| `kernel/mm/` | Heap |
| `kernel/fs/` | RAM file system |
| `kernel/task/` | Task table and scheduler; the switch itself is `kernel/arch/switch.asm` |
| `kernel/shell/` | Line editor, parser and commands |
| `asmlib/` | Math, string, memory and CPU routines |

## Boot sequence
1. The BIOS loads disk sector 0 (stage 1) at `0x7C00` and jumps to it in 16-bit real mode.
2. Stage 1 sets up segments and a stack, then loads stage 2 at `0x7E00`.
3. Stage 2 shows the logo and progress bar, asks the BIOS for the memory map (E820), enables the A20 line and
   reads the kernel to `0x10000`.
4. It loads the GDT, sets `CR0.PE` and far-jumps into 32-bit protected mode.
5. It copies the kernel to `0x100000` (1 MB) and jumps to it.
6. The kernel entry stub clears `.bss`, sets its stack and calls `kernel_main`.

The kernel is loaded low first because real-mode BIOS calls cannot normally
address memory above 1 MB.

## Disk image
| Sector | Content |
|---|---|
| 0 | Stage 1, ending in the boot signature `0xAA55` |
| 1-8 | Stage 2 (4 KB) |
| 9 onward | Kernel binary |

## Physical memory map
| Address | Use |
|---|---|
| `0x00000500` | Boot info: E820 entry count and entries |
| below `0x00007C00` | Real-mode stack |
| `0x00007C00` | Stage 1 |
| `0x00007E00` | Stage 2 |
| `0x00010000`-`0x0007FFFF` | Temporary kernel load area (448 KB) |
| `0x000B8000` | VGA text buffer |
| `0x00100000` | Kernel code, data, `.bss` and stack |
| after the kernel | Heap, including the stacks of background tasks |

## Path of a key press
1. The keyboard raises IRQ 1; the PIC turns it into vector 33.
2. The CPU finds entry 33 in the IDT and jumps to its Assembly stub.
3. The stub saves the registers and calls `interrupt_dispatch` in C++.
4. The dispatcher acknowledges the PIC. The keyboard driver reads the scancode from port
   `0x60`, converts it to a character and puts it in a ring buffer.
5. `iretd` resumes the interrupted code.
6. The shell, asleep in `hlt`, wakes up and reads the character.

CPU exceptions (vectors 0-31) take the same path but end in the panic screen.

## Path of a task switch
1. The timer raises IRQ 0. The stub saves all registers on the running task's stack.
2. `interrupt_dispatch` acknowledges the PIC and calls the timer handler.
3. The handler counts the tick and asks the scheduler for the next task that can run.
4. `task_switch` pushes `ebx esi edi ebp`, stores `esp` in the old task and loads the
   `esp` of the new one.
5. Its `ret` now uses the new task's stack, so the CPU returns through *that* task's
   earlier interrupt, and `iretd` continues it where it was stopped.
