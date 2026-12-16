# TriOS Master Engineering Plan (`plan.md`)

## 1. Project Vision
Transform TriOS from a 32-bit x86 COAL teaching kernel (`v1.1.0`) into a genuine, modular, security-focused desktop operating system written in freestanding C++17 and NASM x86 Assembly, running on QEMU (`qemu-system-i386`) with real kernel, HAL, persistent filesystem, cryptographic authentication, TCP/IP networking, and a full graphical desktop environment rather than web or simulated mockups.

## 2. Current Architecture
- **Bootloader (`boot/stage1.asm`, `boot/stage2.asm`):** 16-bit BIOS MBR (`512` B) -> Stage 2 (`4` KB) with ASCII splash/progress bar, E820 memory map (`0x0500`), non-destructive A20 check, LBA kernel load (`448` KB limit), GDT load, and 32-bit protected-mode jump to `0x100000`.
- **Kernel Core (`kernel/arch/`, `kernel/mm/`, `kernel/task/`):** GDT (Ring-0 + Ring-3 + 32-bit TSS), 256-vector IDT (`0..31` exceptions with `CR2`, `32..47` PIC IRQs including IRQ 12 mouse, `0x80` Ring-3 syscall gate), 4 KB PMM bitmap, 2-level 32-bit paging (`CR0.PG`) with 4 KB stack guard pages, first-fit heap, preemptive 100 Hz round-robin scheduler (8 tasks max), per-process `CR3` `ELF32` loader, and `klog` ring buffer.
- **HAL, Storage & Networking (`kernel/drivers/`, `kernel/fs/`, `kernel/net/`):** VGA `80x25` text, COM1 serial, 100 Hz PIT, PS/2 US keyboard & IRQ 12 mouse, Bochs VBE `1024x768x32` linear framebuffer + double buffer, CMOS RTC clock, PCI bus scanner, PC Speaker audio, primary ATA PIO LBA28 (`0x1F0`), `TRFS v2` persistent hierarchical filesystem (`LBA 1024+`, 64 slots, ACLs), and Intel `82540EM` (`e1000`) NIC with Ethernet/ARP/IPv4/ICMP/DHCP/UDP/DNS/TCP (`net_http_get`).
- **Security (`kernel/security/`):** FIPS 180-4 SHA-256, HMAC-SHA256, PBKDF2-HMAC-SHA256 (`1000` iters), constant-time `ct_equal()`, multi-user store (`system/users.db`, `FS_MODE_PRIVATE`), brute-force lockout throttling, session locking, and admin-restricted `system/audit.log`.
- **Desktop GUI & Apps (`kernel/gui/`):** Immediate-mode compositor, 8x16 bitmap font, 3 wallpapers, Light/Dark themes, Login/Lock screens, Desktop icons & context menu, Window Manager, Taskbar, Start Menu, Global Search, Notification Center, and 10 native apps (`My PC`, `Terminal`, `Browser`, `Settings`, `Task Manager`, `Security Center`, `App Manager`, `Text Editor`, `Calculator`, `Recovery`).

## 3. Technology Stack
- **Languages:** NASM x86 Assembly (`16`-bit & `32`-bit `elf32`), Freestanding C++17 (`clang++ --target=i686-elf -mgeneral-regs-only -ffreestanding -fno-exceptions -fno-rtti`), Python 3 (QMP harness).
- **Build & Emulator:** GNU Make, `ld.lld`, `llvm-objcopy`, `qemu-system-i386` (with `-vga std` + `-netdev user -device e1000`), MSYS2 UCRT64 (Windows) / Ubuntu (CI).

## 4. Repository Audit Summary
- **Baseline (`origin/main` @ `e1af49f`):** `v1.1.0` CLI OS with 21 tests.
- **Local Uncommitted Implementation (`33/33` tests passing):** Complete kernel hardening, HAL drivers (`fb`, `mouse`, `rtc`, `pci`, `audio`, `e1000`), `TRFS v2` folders & ACLs, PBKDF2 auth & audit logging, IPv4/TCP/DNS networking, full `1024x768` Desktop GUI + 10 apps, Recovery auth-bypass fix (`SEC-11`), and audit log ACL fix (`SEC-12`).
- **No Web/Fake Components:** Browser performs real IPv4/DNS/TCP `http://` fetches over `e1000` SLIRP and explicitly reports `HTTP only (no TLS)` rather than simulating HTTPS.

## 5. Feature Inventory & Status

### 6. Completed Features
- [x] Two-stage BIOS bootloader with splash logo, progress bar, E820, A20, protected mode
- [x] GDT, 256-vector IDT, 8259 PIC, CPU exception panic screen with `CR2`
- [x] PMM (4 KB bitmap), 2-level 32-bit paging (`CR0.PG`), task stack guard pages, kernel heap (`kmalloc`/`kfree`)
- [x] Preemptive 100 Hz multitasking, Assembly context switch, TSS, Ring-3 `INT 0x80` syscalls, per-process `CR3` `ELF32` loader (`exec`, `mkelf`)
- [x] Primary ATA PIO disk driver (`0x1F0`) & `TRFS v2` hierarchical persistent filesystem (folders, `uid`, `mode` ACLs, `mtime`, `mkdir`/`rmdir`/`cd`/`pwd`/`chmod`/`cp`/`mv`/`touch`/`grep`/`df`)
- [x] HAL drivers: Bochs VBE `1024x768x32` framebuffer (`fb.cpp`), PS/2 mouse IRQ 12 (`mouse.cpp`), CMOS RTC (`rtc.cpp`), PCI scan (`pci.cpp`), PC Speaker (`audio.cpp`), Intel `e1000` (`e1000.cpp`)
- [x] Cryptographic auth & audit (`sha256.cpp`, `auth.cpp`): SHA-256, HMAC, PBKDF2, multi-user login, throttling, lock screen, `FS_MODE_PRIVATE` protection on `users.db` and `audit.log`
- [x] Networking stack (`net.cpp`): Ethernet, ARP, IPv4, ICMP (`ping`), DHCP, UDP, DNS, TCP (`net_http_get`)
- [x] Desktop GUI & Window Manager: Login/Lock screens, Desktop (wallpaper, draggable icons, context menu), Taskbar (Start, Search, pinned/running apps, tray, RTC Calendar), Start Menu, Global Search, Notification Center
- [x] Native GUI apps: `My PC`, `Terminal`, `Browser` (tabs, URL bar, bookmarks, history, downloads over plaintext HTTP), `Settings` (11 tabs), `Task Manager`, `Security Center`, `App Manager` (ELF launch/install/remove), `Text Editor`, `Calculator` (Asmlib math), `Recovery` (read-only pre-login; admin-gated CLI/reset)
- [x] Dual boot modes (`make run` launches GUI Desktop; `opt/trios=cli` `fw_cfg` runs automated serial CLI tests) & `33/33` QEMU QMP tests passing

### 7. Partially Implemented Features
- [~] **Browser Engine & HTTPS:** Multi-tab UI, bookmarks, history, downloads, and real IPv4/TCP/DNS `http://` text fetching work; **missing TLS 1.2/1.3 (mbedTLS + X.509)**, CSPRNG, and full HTML/CSS/JS layout rendering (Google/Bing HTTPS URLs cannot establish TLS yet).
- [~] **Window Manager:** Drag, minimize, maximize/restore, close, and Z-order work cleanly; corner/edge interactive window resizing and scrollable containers are pending.
- [~] **System Calls (`INT 0x80`) & IPC:** `SYS_WRITE`, `SYS_SLEEP`, `SYS_EXIT`, `SYS_GETPID`, `SYS_TICKS` work with pointer validation; file I/O (`SYS_OPEN`/`SYS_READ`), `SYS_SBRK`, `waitpid`, and IPC remain pending for external Ring-3 GUI apps.
- [~] **Task Manager Metrics:** Lists PID, name, Ring, state, timer ticks, RAM, PMM, ATA sectors, and e1000 TX/RX packet counts; per-process memory/CPU% delta breakdown is not yet tracked.

### 8. Missing Features (Future Production Milestones)
- [ ] **TLS / HTTPS & Hardware CSPRNG:** Entropy harvesting (`RDRAND`/jitter CSPRNG) + reviewed TLS library (mbedTLS) for encrypted Browser HTTPS.
- [ ] **Hardening:** Kernel stack canaries (`-fstack-protector-strong` + `__stack_chk_fail`), W^X `.rodata` protection, first-boot forced password change, and `x86_64` long-mode NX/SMEP/SMAP exploration.
- [ ] **Additional Apps:** Standalone `Image Viewer` (BMP/TGA viewer) and `Screenshot Utility` (capture compositor backbuffer to `.bmp` in `TRFS v2`).
- [ ] **Automated Per-App QMP GUI Tests:** Automated mouse-click tests exercising every app window (`My PC`, `Browser`, `Settings`, `Security Center`, `Recovery` standalone).

## 9. Development Phases
- [x] **Phase 1:** Repository audit and architecture baseline
- [x] **Phase 2:** Two-stage bootloader and bootable 32-bit kernel
- [x] **Phase 3:** CPU initialization, GDT/TSS, IDT/PIC, Assembly toolkit
- [x] **Phase 4:** Memory management (Heap, PMM, 32-bit Paging, Guard Pages)
- [x] **Phase 5:** Drivers & HAL (VGA, serial, PIT, PS/2 kbd/mouse, ATA, Bochs BGA FB, RTC, PCI, PC Speaker, e1000 NIC)
- [x] **Phase 6:** Hierarchical `TRFS v2` filesystem with UID/ACL permissions + validated `INT 0x80` syscalls
- [x] **Phase 7:** Preemptive scheduler, Ring-3 fault isolation, per-process `CR3` `ELF32` loader
- [x] **Phase 8:** 32-bit graphics engine, bitmap font/icons, compositor, window manager
- [x] **Phase 9:** Complete desktop environment (Login/Lock, Desktop, Taskbar, Start Menu, Search, Notifications)
- [x] **Phase 10:** Native GUI applications (My PC, Terminal, Settings, Task Manager, Editor, Calculator, App Manager, Security Center, Recovery)
- [~] **Phase 11:** Networking & Browser (`e1000` + ARP/IPv4/ICMP/DHCP/UDP/DNS/TCP + HTTP Browser **done**; **TLS/HTTPS + CSPRNG pending**)
- [~] **Phase 12:** Authentication, ACL permissions & Security Hardening (PBKDF2, throttling, `FS_MODE_PRIVATE` ACLs, `Recovery` isolation **done**; **stack canaries/CSPRNG pending**)
- [~] **Phase 13:** Integration testing, regression verification & Release (`33/33` tests + visual Desktop check **done**; per-app QMP click tests & TLS/release audit pending)

## 10. Security Roadmap
1. Keep `FS_MODE_PRIVATE` (`0x60`) on `system/users.db` & `system/audit.log`, and keep Recovery pre-login mode strictly read-only (`SEC-11`, `SEC-12` fixed).
2. Add hardware entropy / CSPRNG (`RDRAND` with timer/interrupt jitter mixer) to replace LCG salt generation (`SEC-13`).
3. Integrate reviewed TLS (`mbedTLS` / BearSSL) with certificate validation before allowing HTTPS browsing or credential entry (`SEC-14`).
4. Enable `-fstack-protector-strong` (`SEC-15`) and expand `INT 0x80` file/process syscalls cleanly with `vmm_is_user_accessible()` bounds checks.

## 11. Testing Strategy
- Keep `make clean && make && make test` (`33/33` QEMU QMP tests) green on every edit.
- Keep `sectest` validating SHA-256 NIST vectors, auth throttling, session locking, and ACL enforcement on every build.
- Add QMP `mouse_move`/click scripts for `My PC`, `Settings`, `Browser`, and `Recovery` standalone mode.

## 12. Team Responsibilities (Suggested 3-Developer Split)
- **Developer 1 — Farhan (Kernel, HAL & Storage):** Bootloader, paging/VMM, syscalls (`SYS_READ`/`SYS_OPEN`), ATA/TRFS v2, PCI/`e1000` NIC, Recovery.
- **Developer 2 — Akif (Graphics, Window Manager & Desktop Shell):** Bochs BGA `fb.cpp`, `font.cpp`, `gfx.cpp`, PS/2 mouse, Desktop/Taskbar/Start Menu/Search/Notifications, Image Viewer/Screenshot.
- **Developer 3 — Hamza (Security, Core Apps & Networking):** PBKDF2/SHA-256 auth, Security Center, ACL auditing, My PC, Terminal, Settings, Task Manager, App Manager, TCP/IP + TLS/Browser milestone.

## 13. Known Technical Limitations
- **448 KB Kernel Limit (`boot/stage2.asm`):** Real-mode temporary load buffer (`0x10000..0x7FFFF`) caps `kernel.bin` at `458,752` bytes (currently `143,048` bytes).
- **No TLS/HTTPS Yet:** Browser supports plaintext `http://` (`IPv4`/`DNS`/`TCP`); HTTPS servers (`google.com`/`bing.com` redirects) require TLS integration.
- **32-bit i686 Target & QEMU Scope:** `x86_64` NX/SMEP/SMAP/ASLR unavailable until 64-bit transition; verified in QEMU (`qemu-system-i386`), not bare-metal hardware.

## 14. Prioritized Next Tasks
1. **Interactive App QMP Tests:** Script QMP mouse-click walkthroughs covering Start Menu, `My PC`, `Settings` theme switch, `Recovery` read-only pre-login guard, and `Browser` HTTP fetch.
2. **Entropy & TLS Milestone:** Implement CSPRNG (`RDRAND` + jitter) and integrate BearSSL/mbedTLS for HTTPS.
3. **Missing Utility Apps & Hardening:** Add `Image Viewer`, `Screenshot Utility`, window corner resizing, and `-fstack-protector-strong`.
4. **Team Review & Git Commit:** Present changes to teammates before creating feature branches / commits (nothing pushed).
