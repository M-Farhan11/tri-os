# Current state

**Version:** 1.1.0 + Local Desktop OS Integration (uncommitted on `main`).

## Works
- Two-stage BIOS bootloader (`boot/stage1.asm`, `boot/stage2.asm`) with TriOS splash logo, progress bar, E820 memory map, non-destructive A20 check, and 32-bit protected mode handoff
- 32-bit C++17 & NASM kernel (`kernel/arch/`, `kernel/mm/`, `kernel/task/`): GDT with Ring-3 & TSS, 256-vector IDT with `CR2` page-fault diagnostics, 4 KB PMM bitmap, 2-level paging (`CR0.PG`) with 4 KB stack guard pages, first-fit heap, preemptive 100 Hz scheduler, `INT 0x80` syscalls, per-process `CR3` `ELF32` loader
- Hardware drivers (`kernel/drivers/`): VGA text, COM1 serial, 100 Hz PIT, PS/2 US keyboard, PS/2 mouse (IRQ 12), Bochs VBE `1024x768x32` double-buffered linear framebuffer, CMOS RTC clock, PCI enumeration, PC Speaker audio, ATA PIO LBA28 (`0x1F0`), Intel `82540EM` (`e1000`) NIC
- Persistent hierarchical filesystem (`TRFS v2` at LBA `1024+`, 64 slots, folders, owner UID & ACL modes, `mtime`) with RAM fallback
- Cryptographic authentication & audit (`kernel/security/`): FIPS 180-4 SHA-256, HMAC-SHA256, PBKDF2-HMAC-SHA256 (1000 iters), salted multi-user database (`system/users.db`, `FS_MODE_PRIVATE`), failed-login throttling, Lock Screen, admin-restricted `system/audit.log`
- Networking (`kernel/net/net.cpp`): Ethernet, ARP, IPv4, ICMP (`ping`), DHCP, UDP, DNS (`A` record), TCP (`net_http_get`)
- Graphical Desktop Environment & Apps (`kernel/gui/`): Login/Lock screens, Desktop with draggable icons & context menu, Window Manager (drag/minimize/maximize/close/Z-order), Taskbar (Start, Search, pinned/running apps, Net/Audio/Notif tray, RTC Clock/Calendar), Start Menu, Global Search, Notification Center, My PC, Terminal, Browser (plaintext `http://`), Text Editor, Calculator, Settings (11 tabs), Task Manager, Security Center, App Manager, and Recovery (read-only pre-login diagnostics; admin-gated CLI/reset)
- CLI Shell (via `opt/trios=cli` `fw_cfg`, Recovery `Drop to CLI`, or native Terminal app) with line editing, history, Tab completion, `desktop`, `sectest`, `net`, `ping`, and filesystem v2 commands

## Pending / Not Yet Built
- TLS/HTTPS support & hardware CSPRNG (`RDRAND`/jitter) for encrypted web browsing (Browser currently supports plaintext `http://` over TCP/IPv4/DNS; JS/full DOM layout engine not included)
- Compiler stack protector (`-fstack-protector-strong`) and standalone Image Viewer / Screenshot Utility / window edge-resize
- Automated QMP mouse-click walkthrough tests for every individual GUI app window
- Viva preparation document

## Tests
**33/33 automated QEMU + QMP tests pass** via `make test` (`test_boot` through `test_desktop_gui_boot_and_login`).

## Known limits
- The kernel binary may be at most `458,752` bytes (currently `143,048` bytes)
- `TRFS v2` holds up to 64 files/directories of 64 KB each, normalized path <= 47 chars, persisted at LBA `1024+` inside the 2 MB disk image
- At most 8 tasks with 4 KB guarded kernel/user stacks; Ring-3 syscalls cover `SYS_WRITE`, `SYS_SLEEP`, `SYS_EXIT`, `SYS_GETPID`, `SYS_TICKS` (no `SYS_OPEN`/`SYS_READ`/`SYS_SBRK`/`waitpid` yet)
- Tested in QEMU (`qemu-system-i386`) only, not on real hardware
- US keyboard layout only; numeric keypad digits are ignored
