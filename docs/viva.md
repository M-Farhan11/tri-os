# TriOS Viva Preparation Guide (`docs/viva.md`)

Concise technical answers for presenting **TriOS** (32-bit x86 Assembly & C++17 Desktop OS) in a COAL semester viva, grounded directly in the verified source files.

## 1. Bootloader & Real-to-Protected Mode (`boot/stage1.asm`, `boot/stage2.asm`)
- **Stage 1 (`0x7C00`, `512` B, `0xAA55`):** Loaded by BIOS MBR; resets disk, reads 8 sectors (`stage2.bin`) into `0x7E00` via BIOS `INT 13h`, and far-jumps to `0x0000:0x7E00`.
- **Stage 2 (`0x7E00`, `4` KB):**
  - Displays the TriOS ASCII logo & animated progress bar via BIOS `INT 10h` and mirrors boot messages to COM1 serial (`0x3F8`, checking `0x3FD` UART LSR bit 5).
  - Queries BIOS memory map (`INT 15h, EAX=0xE820`) into `BootInfo` at `0x00000500` (`magic = 0x4F495254`).
  - Enables the **A20 address line** (`a20_is_on` checks wraparound non-destructively between `0x0500` and `0x100500`, restoring both bytes).
  - Loads `kernel.bin` into temporary low RAM (`0x10000..0x7FFFF`, max `458,752` B), disables interrupts, loads the GDT, sets `CR0.PE = 1`, far-jumps to `0x08` 32-bit code selector, copies kernel to `0x100000`, and calls `kernel_main()`.

## 2. Assembly & C++ Interfacing (`asmlib/*.asm`, `kernel/arch/*.asm`)
- **Calling Convention (`32-bit cdecl`):** Arguments pushed right-to-left on stack; caller cleans stack; return value in `EAX` (64-bit in `EDX:EAX`); callee preserves `EBX, ESI, EDI, EBP`.
- **Execution Paths in Assembly:**
  - Interrupt & exception stubs (`interrupts.asm`), GDT/TSS flush (`gdt.asm`), task context switch (`switch.asm`), page-directory load / `CR3` / `CR0.PG` (`paging.asm`), port I/O (`ports.asm`), and `asmlib` checked 32-bit math (`JO`/`DIV` overflow & divide-by-zero checks), `CPUID`, register snapshot, and `REPNE SCASB` string length.

### Performance Assembly (`asmlib/pixel.asm`, `asmlib/sha256.asm`, `asmlib/cpu.asm`)
Measured in the guest with `bench` (best of 5 runs, CPU cycles from `RDTSC`; numbers vary by run under QEMU):

| Routine | Technique | Why it is faster / what to say in the viva |
|---|---|---|
| `asm_rdtsc` | `RDTSC` then `RET` | The 64-bit count is already in `EDX:EAX`, the cdecl 64-bit return pair: one instruction. |
| `asm_fill32` | `REP STOSD` | One string instruction fills a whole row; every rectangle and the wallpaper use it (about 1.2-1.5x C). |
| `asm_blend_row` | packed multiply | Red and blue sit 16 bits apart, so one `IMUL` blends both (255 x 255 = `0xFE01` fits in 16 bits); the colour's share is computed once per row. `bench` checks it matches C bit for bit. |
| `asm_glyph_blit` | `SHL` into carry + `JNC` | Each font bit goes into `CF`; transparent pixels are skipped. The 8 columns are unrolled with a NASM macro: a looped version measured 0.4x of C because of branch overhead, a good example of measuring before claiming. |
| `asm_sha256_compress` | `BSWAP`, `ROR` | FIPS 180-4 block function: `BSWAP` turns the big-endian words around in one instruction; `ROR` is the spec's `ROTR`; `Maj = (a AND b) OR (c AND (a OR b))` saves one operation. Checked by two FIPS vectors in `sectest`. |
| `disasm` | ModRM/SIB decoding | `kernel/shell/disasm.cpp` decodes the kernel's own machine code (`disasm asm_fill32`). Checked against `llvm-objdump` over all 84,904 kernel instructions with no length mismatches. |

`cpuid` decodes vendor, extended family/model, the 48-byte brand string (leaves `0x80000002-4`) and the hypervisor (`CPUID.1:ECX` bit 31, leaf `0x40000000`: `TCGTCGTCGTCG` under QEMU).

## 3. Memory Management (`kernel/mm/pmm.cpp`, `vmm.cpp`, `heap.cpp`)
- **Heap (`heap.cpp`):** First-fit dynamic allocator (`kmalloc`/`kfree`) with forward/backward block coalescing and magic headers.
- **PMM (`pmm.cpp`):** 4 KB frame bitmap initialized above `__kernel_end + heap` using usable E820 regions.
- **VMM / 32-bit Paging (`vmm.cpp`, `paging.asm`):** Two-level x86 page tables (`CR0.PG = 1`, 4 MB page directory + 4 KB PTEs). Maps kernel/heap (`U=0`), `.user_text` (`U=1` read-only), guarded stacks (`0x40000000+` user, `0xE0000000+` kernel, each with an unmapped 4 KB guard page underneath to trap stack overflows cleanly via `#PF` + `CR2`), framebuffer (`0xF0000000+`), `e1000` MMIO BAR, and per-process `CR3` user spaces (`0x50000000..0x503FFFFF`) for `ELF32` binaries.

## 4. Preemptive Multitasking, Ring-3 & `ELF32` (`kernel/task/`, `kernel/arch/syscall.cpp`)
- **Scheduler (`task.cpp`):** PIT IRQ 0 fires at `100 Hz`; `task_on_tick()` increments CPU ticks and calls `schedule()` round-robin across up to 8 tasks, updating `TSS.esp0` (`tss_set_stack`) and `CR3` when switching tasks.
- **Ring-3 Isolation (`gdt.asm`, `interrupts.cpp`, `syscall.cpp`):** Ring-3 uses selectors `0x1B`/`0x23` (`DPL=3`) and invokes kernel services via software interrupt `INT 0x80` (`SYS_WRITE`, `SYS_SLEEP`, `SYS_EXIT`, `SYS_GETPID`, `SYS_TICKS`, `SYS_READ_FILE`, `SYS_TIME`). Every user pointer is checked against active `CR3` page tables via `vmm_is_user_accessible()`. Faults inside Ring 3 terminate only the offending task without halting the kernel (`test_ring3_fault_isolation`).

## 5. Persistent Storage (`ATA PIO` + `TRFS v2`), Auth, Networking & Desktop GUI
- **`TRFS v2` (`ata.cpp`, `ramfs.cpp`):** Primary IDE LBA28 PIO (`0x1F0`) stores superblock at LBA `1024`, 64-entry directory (`is_dir`, `owner_uid`, `mode` hex ACLs, `mtime`), and file data at LBA `1035+`.
- **Security (`sha256.cpp`, `auth.cpp`, `panic.cpp`):** FIPS 180-4 SHA-256 + PBKDF2-HMAC-SHA256 (`1000` iterations), SHA-256/RDTSC-jitter CSPRNG salts, constant-time `ct_equal()`, brute-force throttling (`LoginResult::Throttled`), `FS_MODE_PRIVATE` (`0x60`) on `users.db` and `audit.log`, `-fstack-protector-strong` stack canaries (`__stack_chk_fail`), and isolated read-only pre-login Recovery mode.
- **Networking & Desktop (`e1000.cpp`, `net.cpp`, `fb.cpp`, `desktop.cpp`):** Intel `82540EM` DMA rings run Ethernet/ARP/IPv4/ICMP/DHCP/UDP/DNS/TCP (`net_http_get`), and Bochs VBE `1024x768x32` linear framebuffer + PS/2 mouse IRQ 12 powers the compositor, taskbar, start menu, global search, and 11 native desktop apps (`My PC`, `Terminal`, `Browser`, `Settings`, `Task Manager`, `Security Center`, `App Manager`, `Text Editor`, `Calculator`, `Recovery`, `Image Viewer` + `Screenshot` utility).
