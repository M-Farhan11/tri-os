# Design decisions

| Decision | Reason | Cost |
|---|---|---|
| 32-bit protected mode | Matches the usual x86 COAL syllabus; needs no paging | Limited to 4 GB |
| Own bootloader, no GRUB | Shows the real-mode to protected-mode switch | More to debug |
| Two-stage bootloader | 512 bytes cannot hold the memory map, A20 and disk code | One extra load step |
| BIOS LBA disk reads | No cylinder/head/sector arithmetic | Needs INT 13h extensions |
| Flat segments (base 0, limit 4 GB) | Segmentation is mandatory, but pointers stay simple | No memory protection |
| NASM | Clear Intel syntax, as taught in class | Separate tool from the compiler |
| Clang + LLD | Cross-compiles to bare i686 without building a toolchain | None significant |
| Serial mirror of the screen | Lets tests read kernel output | Small slowdown |
| QEMU only | Same result on every machine | Not checked on real PCs |

## Calling convention
C++ and Assembly meet through **cdecl**: arguments are pushed right to left, the
result returns in `eax`, the caller cleans the stack, and `ebx esi edi ebp` must
be preserved by the called function.
