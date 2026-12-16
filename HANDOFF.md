# TriOS Comprehensive Developer Handoff (`HANDOFF.md`)

> **Audience:** Hamza Ali, Akif Naveed, Farhan (M-Farhan11), and any Cloud/CLI coding agent resuming development on **TriOS**.  
> **Rule:** Never break `main`. Every change must keep `make clean && make && make test` passing (**37/37 tests**) with `0` compiler warnings (`-Wall -Wextra -fstack-protector-strong`).

---

## 1. Executive Project Status
- **Repository:** `https://github.com/M-Farhan11/tri-os.git`
- **Branch / Latest Code Commit:** `main` @ `c82c83a` (`Complete virtual OS hardening, UI polish, Image Viewer, viva docs, 34/34 tests`)
- **Current Milestone:** Virtual Desktop OS semester-project release **complete & verified** on QEMU (`qemu-system-i386`).
- **Build Health:** `0` warnings, `0` errors; `build/kernel.bin` = **`258,664` bytes** out of **`458,752` bytes** maximum allowed (`~290 KB` headroom remaining).
- **Test Health:** **37/37 automated QEMU + QMP tests PASS** (`make test`) + **30/30** Alex bridge unit tests.
- **V3 work (branch `feat/alex-assistant`):** Alex assistant, boot splash, Diagnostics, Security Center rewrite, measured boot/FIM/firewall, priority scheduling, shortcuts/snapping/virtual desktops/clipboard/drag-and-drop. Feature states: [plan.md](plan.md) §6b; threat models: [SECURITY.md](SECURITY.md); tests: [TESTING.md](TESTING.md); roadmap: [ROADMAP.md](ROADMAP.md).
- **Alex v2 + COAL performance (branch `feat/alex-v2`, one commit per roadmap row in [ROADMAP.md](ROADMAP.md)):** window/tab/desktop control, live system queries (`diag_query`), screen context and memory, instant fast path and pooled HTTPS for Alex; `asmlib/pixel.asm` (fills, blending, glyphs), `asmlib/sha256.asm`, `asm_rdtsc`, and the `bench`, extended `cpuid` and `disasm` commands. Details: [ai_assistant.md](ai_assistant.md) §0, [docs/viva.md](docs/viva.md).
- **Target Execution Model:** Pure virtual QEMU machine (`qemu-system-i386`, `-vga std`, PS/2 kbd/mouse, Primary ATA PIO IDE, Intel `82540EM` `e1000` SLIRP NIC); physical bare-metal hardware is explicitly out of scope for this semester project.

---

## 2. Exact Idea vs Implementation Coverage

| Idea / Component | Original Goal | Current Implemented Reality | Pending / Gap |
|---|---|---|---|
| **Two-Stage BIOS Boot** | Stage 1 MBR -> Stage 2 logo, E820, A20, protected mode | **100% Complete.** Non-destructive `a20_is_on`, bounded COM1 LSR, splash + progress bar, E820 `0x500` `BootInfo` | Loading kernels > `458,752` B above 1 MB directly |
| **Assembly + C++ Kernel** | C++17 freestanding + NASM cdecl routines, IDT/GDT/PIC/PIT | **100% Complete.** 256-vector IDT (`CR2` on `#PF`), TSS `0x28`, `-fstack-protector-strong`, 100 Hz PIT, `asmlib` checked math/strings/cpuid | `x86_64` 64-bit long mode (NX/SMEP/SMAP/ASLR) |
| **Memory & Tasking** | PMM, 32-bit paging, guarded stacks, Ring-3 `ELF32`, `INT 0x80` | **100% Complete.** 4 KB PMM bitmap, 2-level paging (`CR0.PG`), guarded stacks (`0x40000000+` / `0xE0000000+`), 8 tasks, isolated `CR3` ELF32, 7 syscalls | Dynamic heap per-user-process (`SYS_SBRK`), `waitpid`, IPC |
| **Persistent Storage** | Real disk FS replacing volatile RAMFS | **100% Complete (`TRFS v2`).** ATA PIO `0x1F0`, LBA `1024+`, 64 slots, hierarchical dirs, UID + hex ACL `mode`, `mtime` | File size > `64 KB`, slots > `64`, wear-leveling/inode bitmap |
| **Desktop GUI & WM** | Windows 11 / Ubuntu-style virtual OS desktop | **95% Complete.** Bochs BGA `1024x768x32` double buffer, PS/2 mouse IRQ 12, hover states, drag/min/max/corner-resize, Login/Lock, Start, Search, Tray, Calendar | Edge-resize (currently bottom-right corner grip) |
| **Native Apps (11 + Utility)** | My PC, Terminal, Browser, Settings, Task Mgr, Security, App Mgr, Editor, Calc, Recovery, Image Viewer, Screenshot | **100% Core Functional.** All 11 apps + `desktop_take_screenshot()` (`.bmp` to `shots/`) integrated and live | Window scrollbar drag thumb (currently `^`/`v` buttons + visual thumb) |
| **Crypto & Security** | Real auth, hashing, throttling, ACLs, audit log | **95% Complete.** FIPS `SHA-256`, `HMAC`, `PBKDF2-SHA256`, SHA-256/`RDTSC` CSPRNG, `FS_MODE_PRIVATE` `0x60` on `users.db`/`audit.log`, pre-login Recovery isolation, `-fstack-protector-strong` | First-boot custom password setup (seeded demo passwords remain for grading) |
| **Networking & Browser** | Real NIC + TCP/IP + HTTP browser (plus future AI agent) | **75% Complete.** Intel `e1000`, Ethernet, ARP, IPv4, ICMP (`ping`), DHCP, UDP, DNS, TCP (`net_http_get`), multi-tab HTTP browser | **TLS 1.2/1.3 (HTTPS)** (`mbedTLS` + X.509) & full HTML/JS DOM engine; **Voice AI Assistant ("Alex")** (see [ai_assistant.md](ai_assistant.md)) |

---

## 3. Complete File Inventory (111 Tracked Files)

- **Boot & Linker:** [boot/stage1.asm](boot/stage1.asm), [boot/stage2.asm](boot/stage2.asm), [kernel/linker.ld](kernel/linker.ld), [Makefile](Makefile)
- **Assembly Toolkit:** [asmlib/cpu.asm](asmlib/cpu.asm), [asmlib/math.asm](asmlib/math.asm), [asmlib/memory.asm](asmlib/memory.asm), [asmlib/string.asm](asmlib/string.asm), [asmlib/pixel.asm](asmlib/pixel.asm), [asmlib/sha256.asm](asmlib/sha256.asm); disassembler [kernel/shell/disasm.cpp](kernel/shell/disasm.cpp)
- **Kernel Arch & Syscalls:** [kernel/kernel.cpp](kernel/kernel.cpp), [kernel/arch/entry.asm](kernel/arch/entry.asm), [kernel/arch/cpu.asm](kernel/arch/cpu.asm), [kernel/arch/gdt.asm](kernel/arch/gdt.asm), [kernel/arch/interrupts.asm](kernel/arch/interrupts.asm), [kernel/arch/interrupts.cpp](kernel/arch/interrupts.cpp), [kernel/arch/paging.asm](kernel/arch/paging.asm), [kernel/arch/ports.asm](kernel/arch/ports.asm), [kernel/arch/switch.asm](kernel/arch/switch.asm), [kernel/arch/panic.cpp](kernel/arch/panic.cpp), [kernel/arch/syscall.cpp](kernel/arch/syscall.cpp)
- **Memory Management:** [kernel/mm/heap.cpp](kernel/mm/heap.cpp), [kernel/mm/pmm.cpp](kernel/mm/pmm.cpp), [kernel/mm/vmm.cpp](kernel/mm/vmm.cpp)
- **Drivers & Storage:** [kernel/drivers/vga.cpp](kernel/drivers/vga.cpp), [kernel/drivers/serial.cpp](kernel/drivers/serial.cpp), [kernel/drivers/timer.cpp](kernel/drivers/timer.cpp), [kernel/drivers/keyboard.cpp](kernel/drivers/keyboard.cpp), [kernel/drivers/mouse.cpp](kernel/drivers/mouse.cpp), [kernel/drivers/fb.cpp](kernel/drivers/fb.cpp), [kernel/drivers/rtc.cpp](kernel/drivers/rtc.cpp), [kernel/drivers/pci.cpp](kernel/drivers/pci.cpp), [kernel/drivers/audio.cpp](kernel/drivers/audio.cpp), [kernel/drivers/ata.cpp](kernel/drivers/ata.cpp), [kernel/drivers/e1000.cpp](kernel/drivers/e1000.cpp), [kernel/fs/ramfs.cpp](kernel/fs/ramfs.cpp)
- **Security, Net, Tasks & Lib:** [kernel/security/sha256.cpp](kernel/security/sha256.cpp), [kernel/security/auth.cpp](kernel/security/auth.cpp), [kernel/net/net.cpp](kernel/net/net.cpp), [kernel/task/task.cpp](kernel/task/task.cpp), [kernel/task/elf.cpp](kernel/task/elf.cpp), [kernel/lib/console.cpp](kernel/lib/console.cpp), [kernel/lib/klog.cpp](kernel/lib/klog.cpp), [kernel/lib/parse.cpp](kernel/lib/parse.cpp)
- **GUI & Applications:** [kernel/gui/font.cpp](kernel/gui/font.cpp), [kernel/gui/gfx.cpp](kernel/gui/gfx.cpp), [kernel/gui/ui.h](kernel/gui/ui.h), [kernel/gui/apps_user.cpp](kernel/gui/apps_user.cpp), [kernel/gui/apps_sys.cpp](kernel/gui/apps_sys.cpp), [kernel/gui/desktop.cpp](kernel/gui/desktop.cpp)
- **Shell & Commands:** [kernel/shell/shell.cpp](kernel/shell/shell.cpp), [kernel/shell/commands_system.cpp](kernel/shell/commands_system.cpp), [kernel/shell/commands_asm.cpp](kernel/shell/commands_asm.cpp), [kernel/shell/commands_memory.cpp](kernel/shell/commands_memory.cpp), [kernel/shell/commands_files.cpp](kernel/shell/commands_files.cpp), [kernel/shell/commands_tasks.cpp](kernel/shell/commands_tasks.cpp)
- **Headers:** `kernel/include/*.h` (`26` header files)
- **Tests & Docs:** [tests/run_tests.py](tests/run_tests.py), [plan.md](plan.md), [HANDOFF.md](HANDOFF.md), [context.md](context.md), [idea.md](idea.md), [architecture.md](architecture.md), [ai_assistant.md](ai_assistant.md), [SECURITY_AUDIT.md](SECURITY_AUDIT.md), [TESTING_REPORT.md](TESTING_REPORT.md), [TECHNICAL_ARCHITECTURE.md](TECHNICAL_ARCHITECTURE.md), [docs/viva.md](docs/viva.md), [docs/current-state.md](docs/current-state.md), [README.md](README.md)

---

## 4. Environment, Build & Run Commands

### Toolchain Installed on Development Host (Windows MSYS2 UCRT64 at `C:\msys64`)
- `nasm 3.02`, `clang++ 23.1.7` (`--target=i686-elf`), `ld.lld 23.1.7`, `llvm-objcopy`, `qemu-system-i386 11.1.4`, `make 4.4.1`, `python3 3.14.11`.

### Running from Windows PowerShell
Always invoke MSYS2 Bash with UCRT64 + `/usr/bin` on `PATH`:
```powershell
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make clean && make'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make test'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'
```

### Default Login & Boot Mode Switching
- **Admin:** `admin` / `trios` (UID `0`, full access to `system/users.db`, `system/audit.log`, Recovery `Drop to CLI` & `Reset User FS`).
- **Standard User:** `guest` / `guest` (UID `1`, denied read/write to `FS_MODE_PRIVATE` files and denied admin actions).
- **GUI vs CLI:** Normal boot (`make run`) enters `desktop_run()`. Passing QEMU `-fw_cfg name=opt/trios,string=cli` skips GUI and enters serial `shell_run()` (used by headless unit tests; type `desktop` in CLI anytime to launch GUI).

---

## 5. Known Issues, Sharp Edges & Critical Rules

1. **Ring-3 Stack Protector Rule:** Never remove `gnu::no_stack_protector` from `.user_text` stubs (`user_sys3`, `userdemo_program`, `userfault_program` in [kernel/shell/commands_tasks.cpp](kernel/shell/commands_tasks.cpp)), and never emit references to `__stack_chk_guard` in Ring-3 code — `.data` is `U=0` (`supervisor-only`), so Ring-3 reading `__stack_chk_guard` triggers `#PF` immediately.
2. **ACL Hex Constants vs C Octal:** In `TRFS v2` (`ramfs.cpp`), owner R/W bits live in the high nibble (`0x40`/`0x20`) and other R/W bits in the low nibble (`0x04`/`0x02`). Always pass `FS_MODE_DEFAULT` (`0x64`), `FS_MODE_PUBLIC` (`0x66`), or `FS_MODE_PRIVATE` (`0x60`) — **never** C octal literals (`060` = `0x30`, `064` = `0x34`).
3. **448 KB Kernel Cap (`MAX_KERNEL_BYTES = 458752`):** Currently `258,664` bytes. If adding heavy assets, AI speech buffers, or TLS code, either keep them out-of-kernel (Host Bridge / `.elf` apps on `TRFS v2` disk) or upgrade `stage2.asm` to read chunks directly above `1 MB`.
4. **No TLS / HTTPS (`SEC-14`):** `net_http_get()` in `kernel/net/net.cpp` only implements plaintext HTTP/1.x over TCP. `https://` URLs return `HttpStatus::TlsUnsupported`.
5. **No 64-bit Division/Modulo (`/` or `%`) or SSE/FPU in C++ Kernel Code:** `Makefile` uses `-mgeneral-regs-only` without linking `libgcc`; use 32-bit math, bitshifts, or `asmlib`.
6. **PS/2 Numpad & Non-US Keyboards:** `keyboard.cpp` handles Set 1 US QWERTY; extended numpad digits are ignored.
9. **Ephemeral TCP ports:** `net_http_get` uses a rolling local port; reusing a port within one tick made SLIRP drop the second SYN (Alex ack bug).
10. **Integrity manifest:** `make` stamps LBA 1000 via `tools/manifest.py` using `llvm-nm` for `__data_start`; editing `stage2.bin`/`kernel.bin` after the build makes `integrity` report MISMATCH (by design).
7. **Dual-Screen Buffer / Frame Timing:** Any code waiting on `"desktop: fb ready"` via serial relies on `desktop_run()` calling `render_all(); fb_present();` **before** writing `"desktop: fb ready\n"` so QMP `screendump` never captures a half-blitted frame.
8. **Git Policy (`CLAUDE.md`):** Never force-push and never add AI attribution trailers (`Co-Authored-By`, etc.) to commits.

---

## 6. Pending Work & Next Recommended Tasks
1. **Alex is built** (see [ai_assistant.md](ai_assistant.md), keys: [ALEX_KEYS_SETUP.txt](ALEX_KEYS_SETUP.txt)). Run `python tools/alex_bridge.py` beside `make run`. Next: the PLANNED rows in [plan.md](plan.md) §6b.
2. **Optional TLS 1.2/1.3 Milestone:** Integrate BearSSL/mbedTLS + `csprng_bytes()` + X.509 root bundle for real HTTPS inside Browser (or offload HTTPS via QEMU Host Bridge).
3. **Additional QMP GUI Click Tests:** Extend `tests/run_tests.py` to click through `My PC` file creation/navigation, `Settings` Dark/Light & Accent switches, and `Browser` HTTP fetches against a local Python `http.server` in test teardown.
4. **Per-Process ELF32 Heap / IPC Syscalls:** Add `SYS_SBRK` / `SYS_WAITPID` if deploying standalone multi-page Ring-3 GUI applications.
