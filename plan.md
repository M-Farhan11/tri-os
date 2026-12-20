# TriOS Master Engineering Plan (`plan.md`)

## 1. Project Vision
Transform TriOS from a 32-bit x86 COAL teaching kernel (`v1.1.0`) into a virtual Windows/Ubuntu-style desktop operating system written in freestanding C++17 and NASM x86 Assembly, running cleanly inside `qemu-system-i386` with genuine kernel, storage, crypto, networking, and GUI subsystems rather than web or simulated mockups.

## 2. Current Architecture
- **Bootloader (`boot/stage1.asm`, `boot/stage2.asm`):** 16-bit BIOS MBR (`512` B) -> Stage 2 (`4` KB) with ASCII splash/progress bar, E820 memory map (`0x0500`), non-destructive A20 check, LBA kernel load (`448` KB limit), GDT load, and 32-bit protected-mode jump to `0x100000`.
- **Kernel Core (`kernel/arch/`, `kernel/mm/`, `kernel/task/`):** GDT (Ring-0 + Ring-3 + 32-bit TSS), 256-vector IDT (`CR2` page-fault readout, IRQ 12 mouse, `0x80` syscall gate), `-fstack-protector-strong` stack canaries, 4 KB PMM bitmap, 2-level 32-bit paging (`CR0.PG`) with 4 KB stack guard pages, first-fit heap, preemptive 100 Hz round-robin scheduler (8 tasks max) with a Blocked state and counting semaphores, per-process `CR3` `ELF32` loader, `klog`, and 7 syscalls (`SYS_WRITE`, `SYS_SLEEP`, `SYS_EXIT`, `SYS_GETPID`, `SYS_TICKS`, `SYS_READ_FILE`, `SYS_TIME`).
- **Virtual HAL, Storage & Networking (`kernel/drivers/`, `kernel/fs/`, `kernel/net/`):** VGA `80x25` text, COM1 serial, 100 Hz PIT, PS/2 US keyboard & IRQ 12 mouse, Bochs VBE `1024x768x32` linear framebuffer + double buffer, CMOS RTC clock, PCI bus scanner, PC Speaker audio, primary ATA PIO LBA28 (`0x1F0`), `TRFS v2` persistent hierarchical filesystem (`LBA 1024+`, 64 slots, ACLs), and Intel `82540EM` (`e1000`) NIC with Ethernet/ARP/IPv4/ICMP/DHCP/UDP/DNS/TCP (`net_http_get`).
- **Security (`kernel/security/`):** FIPS 180-4 SHA-256, HMAC-SHA256, PBKDF2-HMAC-SHA256 (`1000` iters), SHA-256/`RDTSC` CSPRNG (`csprng_bytes`), constant-time `ct_equal()`, multi-user store (`system/users.db`, `FS_MODE_PRIVATE`), brute-force lockout throttling, session locking, and admin-restricted `system/audit.log`.
- **Desktop GUI & 11 Apps (`kernel/gui/`):** Compositor with button hover states, 8x16 font, 4 wallpapers (`Indigo`, `Teal`, `Slate`, `Ubuntu`), customizable accent colors, Light/Dark themes, Login/Lock screens with RTC clock, Desktop icons & context menu, corner-resizable Windows, Taskbar (4-pane Start, Search, 5 pinned apps, active-window underline, Net/Audio/Screenshot/Bell tray, RTC Calendar), Start Menu, Global Search, Notification Center, `My PC` (sidebar, scroll, `.bmp`/`.elf` actions), `Terminal` (chips, colored `user@trios:/cwd$` prompt, Tab completion, scroll), `Browser` (`about:home` + real `http://` + scroll), `Settings` (11 tabs), `Task Manager` (%CPU, ELF launch, Sync tab for the producer-consumer demo), `Security Center`, `App Manager`, `Text Editor`, `Calculator`, `Image Viewer`, `Screenshot Utility`, and `Recovery` (isolated pre-login read-only diagnostics).

## 3. Technology Stack
- **Languages:** NASM x86 Assembly (`16`-bit & `32`-bit `elf32`), Freestanding C++17 (`clang++ --target=i686-elf -mgeneral-regs-only -ffreestanding -fno-exceptions -fno-rtti -fstack-protector-strong`), Python 3 (QMP harness).
- **Build & Emulator:** GNU Make, `ld.lld`, `llvm-objcopy`, `qemu-system-i386`, MSYS2 UCRT64 (Windows) / Ubuntu (CI).

## 4. Repository Audit Summary & Status
- **Verified Build & Test Suite:** `43/43` automated QEMU + QMP tests + `45/45` bridge unit tests passing (`build/kernel.bin` = `355,832` B < `458,752` B limit, `0` compiler warnings).

### 5. Completed Features
- [x] Bootloader splash logo, progress bar, E820, non-destructive A20, protected mode
- [x] GDT/TSS, 256-vector IDT (`CR2`), `-fstack-protector-strong` stack canaries, PMM, 2-level paging, guarded stacks, heap
- [x] Preemptive scheduler, Ring-3 `INT 0x80` syscalls (incl. `SYS_READ_FILE`, `SYS_TIME`), per-process `CR3` `ELF32` loader
- [x] ATA PIO + `TRFS v2` hierarchical persistent filesystem with UID/ACL modes
- [x] Virtual HAL drivers: Bochs VBE `1024x768x32` FB, PS/2 mouse IRQ 12, RTC, PCI, PC Speaker, Intel `e1000` NIC
- [x] CSPRNG + SHA-256/HMAC/PBKDF2 auth, brute-force throttling, Lock Screen, `FS_MODE_PRIVATE` ACLs, audit log, pre-login Recovery isolation
- [x] Networking stack (`e1000` ARP/IPv4/ICMP/DHCP/UDP/DNS/TCP `net_http_get`)
- [x] Windows/Ubuntu-grade Desktop GUI: hover states, corner-resizable windows, Taskbar, Start Menu, Search, Notifications, `My PC` (sidebar/scroll), `Terminal` (chips/Tab/scroll), `Browser` (`about:home`/HTTP/scroll), `Settings` (4 accents/4 wallpapers), `Task Manager` (%CPU), `Security Center`, `App Manager`, `Text Editor`, `Calculator`, `Image Viewer`, `Screenshot` BMP capture, `Recovery`
- [x] Process synchronization: `Blocked` task state, counting semaphores, producer-consumer bounded buffer with kill cleanup, `sem` / `semtest` commands, Task Manager Sync tab
- [x] CPU scheduling simulator `sched`: FCFS, SJF, SRTF, Round Robin (`q=N`), Priority (non-preemptive + preemptive), Gantt charts and averages
- [x] Automated QMP mouse-click & keyboard GUI tests (`test_desktop_apps_and_recovery_security`) + [Viva guide](docs/viva.md)

### 6. Partially / Future Scope (Beyond Current Virtual Semester Milestone)
- [~] **Browser HTTPS/TLS & Full HTML Engine (`SEC-14`):** Plaintext `http://` over `e1000` SLIRP works cleanly; TLS 1.2/1.3 (mbedTLS + X.509) & JS/CSS layout remain future milestones (`[HTTPS N/A]` surfaced honestly in UI)
- [ ] **First-Boot Password Wizard & Physical Hardware Drivers:** Pre-seeded demo passwords and QEMU-only virtual hardware per semester-project agreement

## 6b. V3 Feature Inventory (Advanced OS Engineering Specification)

States: NOT STARTED, PLANNED, IN PROGRESS, IMPLEMENTED (code works, manual check only), TESTED (automated test), VERIFIED (tested + reviewed on screen), BLOCKED (target or budget prevents it). Owner: Akif unless noted.

| Feature | State | Where | Notes |
|---|---|---|---|
| Alex voice assistant (text + voice in, speech out) | TESTED | `kernel/gui/assistant.cpp`, `tools/alex_bridge.py` | Live Gemini/Groq calls need keys in `.env` |
| Alex restricted service (allowlist, approval, audit, lock refusal) | TESTED | same | |
| Linux/Windows-style boot splash | VERIFIED | `kernel/gui/bootsplash.cpp` | Real init stages only |
| Priority scheduling (1..4 ticks/turn), `nice` | TESTED | `kernel/task/task.cpp` | Weighted round-robin, not preemptive priority |
| Kernel counters (IRQ, syscalls, faults, ctx switches, ATA, auth) | TESTED | `kernel/include/kstat.h` | |
| System Diagnostics app (8 tabs, graphs, process explorer, export) | VERIFIED | `kernel/gui/diagnostics.cpp` | Unsupported metrics show N/A |
| Measured boot + runtime kernel check | TESTED | `kernel/security/integrity.cpp`, `tools/manifest.py` | Hashed, not signed |
| File integrity monitoring | TESTED | same | On-demand scan |
| Firewall + network event log | TESTED | `kernel/net/firewall.cpp` | Stateless, 8 rules |
| Security Center (live status, integrity, firewall, events, accounts, roadmap) | VERIFIED | `kernel/gui/apps_sys.cpp` | |
| Session expiration (idle auto-lock) | IMPLEMENTED | `kernel/gui/desktop.cpp` | Default 10 min |
| Keyboard shortcuts (rebindable) + Ctrl/Alt/Super | IMPLEMENTED | `keyboard.cpp`, `desktop.cpp`, Settings > Keyboard | |
| Window snapping (edges + Alt+arrows) | VERIFIED | `desktop.cpp` | |
| Virtual desktops (4) | IMPLEMENTED | `desktop.cpp` | |
| Clipboard service + history + privacy | IMPLEMENTED | `kernel/gui/clipboard.cpp` | Text only |
| Drag and drop (My PC → Editor / Image Viewer / Terminal / Alex) | IMPLEMENTED | `desktop.cpp`, `apps_user.cpp` | Files only |
| Screenshot | TESTED | existing | |
| Screen recording, recent files, search index, night light, localization | PLANNED | ROADMAP.md | |
| IPC, `SYS_SBRK`, watchdog, crash dumps | PLANNED | ROADMAP.md | |
| Disk encryption, signed updates, RBAC/MAC, app permissions | PLANNED | SECURITY.md | Shown as NOT IMPLEMENTED in Security Center |
| Blocked task state, `task_block` / `task_unblock` (Haider) | TESTED | `kernel/task/task.cpp` | The shell (task 0) can never block |
| Counting semaphores, FIFO wake-up (Haider) | TESTED | `kernel/task/sem.cpp` | Kernel tasks only; no syscall yet |
| Producer-consumer + `on_kill` cleanup, `sem` command (Haider) | TESTED | `kernel/task/prodcons.cpp`, `commands_tasks.cpp` | |
| Scheduling simulator `sched` (6 algorithms) (Haider) | TESTED | `kernel/shell/commands_sched.cpp` | Simulation only; the real scheduler is unchanged |
| Task Manager Sync tab + Alex tab routing (Haider) | TESTED | `kernel/gui/apps_sys.cpp`, `tools/alex_bridge.py` | QMP click + pixel test |
| Multi-monitor, USB, ACPI, KASLR, NX, kernel modules | BLOCKED | ROADMAP.md | QEMU i386 target / kernel budget |

## 7. Development Phases
- [x] **Phases 1–10:** Bootloader, Kernel, Memory, HAL, `TRFS v2`, Multitasking/ELF32, Graphics, Desktop & All 11 Native Apps
- [~] **Phases 11–13:** `e1000` HTTP/DNS/TCP Networking (`done`), CSPRNG & Stack Canaries (`done`), `43/43` Automated QMP GUI & Security Verification (`done`), Viva Prep (`done`); optional TLS/HTTPS (`pending future`)

## 8. Team Responsibilities
- **Developer 1 — Farhan (Kernel, HAL & Storage):** Bootloader, paging/VMM, syscalls, ATA/`TRFS v2`, PCI/`e1000` NIC, Recovery.
- **Developer 2 — Akif (Graphics, Window Manager & Desktop Shell):** Framebuffer `fb.cpp`, icons/themes `gfx.cpp`, mouse, window drag/resize/hover, Desktop/Taskbar/Start Menu/Search/Notifications, Image Viewer/Screenshot.
- **Developer 3 — Hamza (Security, Core Apps & Networking):** CSPRNG/PBKDF2 auth, stack canaries, Security Center, My PC, Terminal, Settings, Task Manager, App Manager, TCP/IP + Browser.
- **Developer 4 — Haider (Synchronization & Scheduling):** Blocked state, semaphores, producer-consumer, `sem`/`semtest`, `sched` simulator, Task Manager Sync tab.
