# Architecture

## Layers
```
Shell (C++)            commands, line editing, history
Services (C++)         heap | RAM file system | kprintf
Drivers (C++)          VGA text | keyboard | timer | serial
CPU layer (ASM + C++)  GDT, IDT, ISR/IRQ stubs, port I/O
Asm toolkit (ASM)      math, strings, memory, CPUID, registers
Bootloader (ASM)       stage 1 (512 bytes), then stage 2
```
A layer only calls the layers below it.

## Boot sequence
1. The BIOS loads disk sector 0 (stage 1) at `0x7C00` and jumps to it in 16-bit real mode.
2. Stage 1 sets up segments and a stack, then loads stage 2 at `0x7E00`.
3. Stage 2 asks the BIOS for the memory map (E820), enables the A20 line and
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
| after the kernel | Heap |
