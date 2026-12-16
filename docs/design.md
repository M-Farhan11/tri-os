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

## Modules

**Boot screen.** The bar moves only after a real step has finished. Each cell adds a
50 ms pause, because booting would otherwise be too fast to see. It must be drawn in
stage 2 before the mode switch: BIOS output does not exist in protected mode.

**Interrupts.** The CPU pushes an error code for only some exceptions. The other
stubs push a 0, so one C++ structure describes every case.

**Keyboard.** The handler only stores keys in a ring buffer. The slow work
happens outside the interrupt.

**Heap.** First fit: take the first free block that is large enough and split off
the rest. Freed blocks merge with free neighbours to limit fragmentation. Each
header carries a marker, so a double free or a bad pointer causes a panic
instead of silent damage. The cost is a linear search, which is fine at this scale.

**RAM file system.** A fixed table of 32 entries with contents on the heap. New
content is fully built before the old is freed, so a failed write changes nothing.

**Shell.** Commands are rows in tables. Adding one means writing a handler and
adding a row; `help` picks it up automatically.

**Assembly math.** C++ cannot read the overflow flag and signed overflow is
undefined behaviour there, so `calc` uses Assembly with `seto`. `idiv` crashes on a
zero divisor and on -2^31 / -1, so both are checked first.

## Testing
`tests/run_tests.py` boots the real image in QEMU, presses emulated keys and reads
the serial mirror of the screen. Nothing is mocked, so a passing test covers the
bootloader, drivers and shell together.
