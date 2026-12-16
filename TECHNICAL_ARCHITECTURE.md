# TriOS Technical Architecture

For narrative architecture notes, see [docs/architecture.md](docs/architecture.md) and [docs/design.md](docs/design.md). This document summarizes the verified implementation details.

## 1. Execution Layers & Calling Convention
- **ABI:** 32-bit cdecl between freestanding C++17 (`-mgeneral-regs-only -ffreestanding -fno-exceptions -fno-rtti`) and NASM Assembly (`elf32`). Arguments on stack right-to-left, return in `eax`, callee preserves `ebx esi edi ebp`.
- **Privilege & Isolation Model:**
  - GDT selectors: `0x08` kernel code (Ring 0), `0x10` kernel data (Ring 0), `0x1B` user code (Ring 3), `0x23` user data (Ring 3), `0x28` 32-bit TSS (`tss_set_stack()` updates `esp0` on task switch).
  - 2-level 32-bit x86 paging (`CR0.PG`): identity-maps low memory, kernel, and heap (`U=0`), `.user_text` (`U=1` read-only), guarded kernel stacks (`0xE0000000+`), guarded user stacks (`0x40000000+`), Bochs VBE linear framebuffer (`0xF0000000+`) and `e1000` MMIO BAR, and per-process isolated `ELF32` `CR3` page directories (`0x50000000..0x50400000`).

## 2. Boot, Memory & Disk Layout
| Location | Size / Role |
|---|---|
| `0x00000500` | `BootInfo` (`magic = 0x4F495254` `"TRIO"`, E820 count, up to 32 entries) |
| `0x00007C00` | Stage 1 boot sector (`512` bytes, `0xAA55`) |
| `0x00007E00` | Stage 2 loader (`4,096` bytes / 8 sectors) |
| `0x00010000–0x0007FFFF` | Temporary kernel load buffer (`458,752` B max kernel binary; currently `143,048` B) |
| `0x000B8000` | 80×25 VGA text buffer |
| `0x00100000` | Kernel `.text.entry`, `.text`, `.user_text` (`4 KB` aligned), `.rodata`, `.data`, `.bss` |
| `__kernel_end` | First-fit heap (up to `16 MB`) followed by PMM 4 KB page frames |
| `0x40000000+` | Guarded Ring-3 user stacks (`4 KB` unmapped guard + `4 KB` R/W user stack) |
| `0x50000000–0x503FFFFF` | Isolated per-process `ELF32` `PT_LOAD` user virtual address space |
| `0xE0000000+` | Guarded kernel stacks (`4 KB` unmapped guard + `4 KB` R/W kernel stack) |
| `0xF0000000+` | Bochs VBE `1024x768x32` linear framebuffer + PMM backbuffer |
| Disk LBA `1024+` | `TRFS v2` superblock (`1024`), 64-entry directory (`1025–1034`), file data (`1035+`) |

## 3. HAL, Security, Networking & Desktop Architecture
- **Boot Target Switching (`kernel/kernel.cpp`):** Reads QEMU `fw_cfg` (`0x510`/`0x511`) for `opt/trios=cli`. By default (`make run`), initializes Bochs VBE `1024x768x32` + PS/2 mouse + RTC + `e1000` + Auth + `TRFS v2` and launches `desktop_run()`; headless tests pass `-fw_cfg name=opt/trios,string=cli` for serial CLI (`desktop` command starts GUI from CLI anytime).
- **IDT & Syscalls (`kernel/arch/interrupts.cpp`, `syscall.cpp`):** Vectors `0–31` route Ring-0 faults to `panic()` (`CR2` on `#PF`) and terminate Ring-3 faults safely; vectors `32–47` handle PIC IRQs (`IRQ 1` keyboard, `IRQ 12` PS/2 mouse); vector `0x80` (`DPL=3`) validates user pointers via `vmm_is_user_accessible()`.
- **Security (`kernel/security/sha256.cpp`, `auth.cpp`, `fs/ramfs.cpp`):** Salted PBKDF2-HMAC-SHA256 (`1000` iterations), constant-time `ct_equal()`, failed-attempt throttling, session locking, `FS_MODE_PRIVATE` (`0x60`) protection on `system/users.db` and `system/audit.log`, and read-only unauthenticated pre-login Recovery mode.
- **Networking (`kernel/drivers/e1000.cpp`, `kernel/net/net.cpp`):** PCI Intel `82540EM` DMA rings powering Ethernet, ARP, IPv4, ICMP (`ping`), DHCP, UDP, DNS, and TCP (`net_http_get()`).
- **GUI & Apps (`kernel/gui/`):** Immediate-mode compositor over 32-bit backbuffer, 8×16 bitmap font, 16×16/24×24/32×32 pixel icons, Light/Dark themes, Login/Lock screens, Window Manager, Taskbar, Start Menu, Global Search, Notification Center, and 10 native applications (`My PC`, `Terminal`, `Browser`, `Settings`, `Task Manager`, `Security Center`, `App Manager`, `Text Editor`, `Calculator`, `Recovery`).
