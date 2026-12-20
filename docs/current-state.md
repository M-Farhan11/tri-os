# Current state

**Version:** 1.1.0 + Virtual Desktop OS Suite (`a0cf4a4`..HEAD on `main`).

## Works
- Two-stage BIOS bootloader (`boot/stage1.asm`, `boot/stage2.asm`) with TriOS splash logo, progress bar, E820 memory map, non-destructive A20 check, and 32-bit protected mode handoff
- Hardened 32-bit C++17 & NASM kernel (`kernel/arch/`, `kernel/mm/`, `kernel/task/`): GDT (Ring-0/3 + TSS), 256-vector IDT (`CR2` diagnostics), `-fstack-protector-strong` stack canaries, 4 KB PMM bitmap, 2-level paging (`CR0.PG`) with stack guard pages, heap, preemptive 100 Hz scheduler, `INT 0x80` syscalls (`SYS_WRITE`, `SYS_SLEEP`, `SYS_EXIT`, `SYS_GETPID`, `SYS_TICKS`, `SYS_READ_FILE`, `SYS_TIME`), per-process `CR3` `ELF32` loader
- Virtual hardware drivers (`kernel/drivers/`): VGA text, COM1 serial, 100 Hz PIT, PS/2 US keyboard & IRQ 12 mouse, Bochs VBE `1024x768x32` linear framebuffer + double buffer, CMOS RTC clock, PCI enumeration, PC Speaker audio, ATA PIO LBA28, Intel `82540EM` (`e1000`) NIC
- Persistent hierarchical filesystem (`TRFS v2` at LBA `1024+`, 64 slots, folders, owner UID & ACL modes, `mtime`)
- Crypto & Security (`kernel/security/`): FIPS 180-4 SHA-256, HMAC-SHA256, PBKDF2-HMAC-SHA256 (`1000` iters), SHA-256/`RDTSC` CSPRNG (`csprng_bytes`), salted `system/users.db` (`FS_MODE_PRIVATE`), brute-force throttling, Lock Screen, admin-restricted `system/audit.log`
- Networking (`kernel/net/net.cpp`): Ethernet, ARP, IPv4, ICMP (`ping`), DHCP, UDP, DNS (`A` record), TCP (`net_http_get`)
- Windows/Ubuntu-style Desktop Environment & 11 Native Apps (`kernel/gui/`): Hover states, corner-resizable/maximizable windows, Login/Lock screens with RTC clock, Desktop icons & context menu, Taskbar (Start icon, Search, 5 pinned apps, active window indicator, Net/Audio/Screenshot/Bell tray, RTC Clock+Calendar), Start Menu, Global Search, Notification Center, **My PC** (sidebar, breadcrumbs, scroll, file ops, `.bmp`/`.elf` launch), **Terminal** (quick chips, colored `user@trios:/cwd$` prompt, Tab completion, scroll), **Browser** (`about:home` + real `http://` + scroll), **Settings** (11 tabs, 4 wallpapers incl. Ubuntu Sunset, 4 accent colors), **Task Manager** (%CPU, RAM/Disk/Net, ELF launch), **Security Center**, **App Manager**, **Text Editor**, **Calculator**, **Image Viewer** (`pics/trios.bmp` + live BMP parser), **Screenshot Utility**, and **Recovery** (isolated pre-login read-only diagnostics)
- Semester-project docs incl. [Viva guide](viva.md)

## Added in V3 (branch `feat/alex-assistant`)
- **Alex** voice assistant (taskbar pill, `Ctrl+Alt+A`) with host bridge `tools/alex_bridge.py` (Gemini → Groq → local rules, Whisper speech-to-text, OS text-to-speech); state-changing commands need an Allow click; every action audited
- Boot splash with real init stages; System Diagnostics app; Security Center with measured boot, FIM, firewall, event search, auto-lock
- Priority scheduling (`nice`), kernel counters, `diag`, `fw`, `integrity`, `fim` commands
- Desktop: rebindable shortcuts (Ctrl/Alt/Super), window snapping, 4 virtual desktops, clipboard history with privacy rules, drag-and-drop from My PC

## Added in Alex v2 + COAL performance (branch `feat/alex-v2`)
- Alex controls windows (close, minimize, maximize, restore, snap, front), virtual desktops and app tabs; answers live questions (CPU, memory, disk, network, tasks, uptime, windows, security) in a spoken sentence; sees the focused app/tab with every poll; remembers the last six turns
- Faster Alex: exact commands answered without the LLM, kept-alive HTTPS, 100 ms polling while busy, early speech
- Assembly: `asm_rdtsc`, `REP STOSD` fills, packed alpha blending, carry-flag glyph blitting, SHA-256 compression; `bench`, extended `cpuid` and a `disasm` x86 disassembler

## Added in synchronization + scheduling (Haider, PRs #22-#29)
- `Blocked` task state with `task_block()` / `task_unblock()`; blocked tasks use no CPU and show as `blocked` in `ps`, `top` and Task Manager
- Counting semaphores (`kernel/task/sem.cpp`): blocking `sem_wait`, FIFO `sem_signal`, killed waiters skipped; `semtest` self-test
- Producer-consumer demo (`start producer`, `start consumer`): 5-slot bounded buffer with `empty`, `full` and `mutex`; an `on_kill` hook gives back what a killed task held; `sem` shows the live state
- `sched` scheduling simulator: FCFS, SJF, SRTF, Round Robin (`q=N`), Priority (non-preemptive and preemptive), with Gantt charts, turnaround/waiting times and the best average (the real scheduler is unchanged)
- Task Manager **Sync** tab with the live buffer, semaphores and Start/Stop buttons; Alex opens it ("open the sync tab in task manager")

## Still Outside Scope (Virtual QEMU Semester Project)
- **TLS / HTTPS (`SEC-14`) & Full JS/CSS Engine:** Browser runs plaintext `http://` over `e1000` SLIRP cleanly; sites enforcing HTTPS require a future mbedTLS + X.509 integration
- **Physical Hardware:** Virtual QEMU execution target only (`qemu-system-i386`); no bare-metal UEFI, USB, AHCI, or ACPI power management

## Tests
**43/43 automated QEMU + QMP tests pass** via `make test`, plus 45 bridge unit tests (`python tools/test_alex_bridge.py`). See [TESTING.md](../TESTING.md).

## Known limits
- The kernel binary limit is `458,752` bytes (currently `355,832` bytes)
- Semaphores are for kernel tasks only; Ring-3 programs have no semaphore system call yet
- `TRFS v2` holds up to 64 files/folders of 64 KB each, normalized path <= 47 chars, persisted at LBA `1024+` inside the 2 MB image
- US keyboard layout only; numeric keypad digits are ignored
