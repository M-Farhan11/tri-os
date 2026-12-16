# TriOS System Architecture — High-Level & Low-Level Design (`architecture.md`)

> Authoritative reference for TriOS's internal layering, memory/disk layouts, execution paths, and C++/Assembly interfaces across the entire codebase (`main` @ `c82c83a`).

---

## 1. High-Level Design (HLD)

TriOS is organized as a **strict bottom-up layered monolithic 32-bit x86 operating system** where lower layers expose narrow hardware/kernel primitives and upper layers compose OS services, security boundaries, networking, and the graphical desktop:

```text
+---------------------------------------------------------------------------------+
| 7. USER / DESKTOP LAYER  (kernel/gui/)                                          |
|    Login/Lock Screen | Start | Search | Taskbar | Tray | Context Menu           |
|    11 Native Apps: My PC, Terminal, Browser, Settings, TaskMgr, SecurityCenter, |
|    AppMgr, TextEditor, Calculator, ImageViewer (+Screenshot), Recovery          |
|    (Future AI Agent Hook: AppId::Assistant "Alex" intent router)                |
+---------------------------------------------------------------------------------+
| 6. SHELL & APP RUNTIME   (kernel/shell/, kernel/task/elf.cpp)                   |
|    Line Editor | Tab Completion | 5 Command Groups | console_set_sink() Bridge  |
|    Isolated ELF32 Loader (0x50000000..0x503FFFFF per-process CR3)               |
+---------------------------------------------------------------------------------+
| 5. CORE OS SERVICES      (kernel/fs/, kernel/security/, kernel/net/, task/)     |
|    TRFS v2 (Folders, UID, ACLs) | PBKDF2 Auth + CSPRNG + Audit Log              |
|    IPv4 Stack (ARP/ICMP/DHCP/UDP/DNS/HTTP-TCP) | Preemptive 100Hz Scheduler     |
+---------------------------------------------------------------------------------+
| 4. VIRTUAL HAL DRIVERS   (kernel/drivers/)                                      |
|    Bochs VBE FB (1024x768x32) | PS/2 Kbd (IRQ1) & Mouse (IRQ12) | PIT (IRQ0)   |
|    COM1 Serial (0x3F8) | VGA Text (0xB8000) | CMOS RTC | PC Speaker | ATA | PCI | e1000
+---------------------------------------------------------------------------------+
| 3. MEMORY & PROTECTION   (kernel/mm/, kernel/arch/paging.asm, syscall.cpp)      |
|    First-Fit Heap | 4 KB PMM Bitmap (E820) | 2-Level Paging (CR0.PG)            |
|    4 KB Unmapped Guard Pages | GDT (Ring-0/3) + TSS (0x28) | INT 0x80 Syscalls  |
+---------------------------------------------------------------------------------+
| 2. CPU, INTERRUPT & ASM SUBSTRATE  (kernel/arch/*.asm, asmlib/*.asm)            |
|    256-vector IDT | 8259 PIC | Panic + __stack_chk_fail | 32-bit cdecl Toolkit  |
+---------------------------------------------------------------------------------+
| 1. BOOTLOADER            (boot/stage1.asm, boot/stage2.asm)                     |
|    MBR Sector 0 (0x7C00) -> Stage 2 (0x7E00: E820, A20, Splash, GDT, CR0.PE=1)  |
+---------------------------------------------------------------------------------+
```

### Dual Runtime Boot Selection (`kernel/kernel.cpp`)
`kernel_main()` probes QEMU's `fw_cfg` device on I/O ports `0x510`/`0x511`:
- **Default Virtual Desktop Mode (`make run`):** `opt/trios` absent -> launches `desktop_run()` (`fb_init(1024, 768)` + Login Screen).
- **Headless CLI Test Mode (`make test`):** QEMU receives `-fw_cfg name=opt/trios,string=cli` -> skips `desktop_run()` and enters serial/VGA `shell_run()`. Typing `desktop` in CLI enters `desktop_run()`, and admin Recovery **Drop to CLI** cleanly tears down VBE (`fb_shutdown()`, `vga_init()`) and falls back into `shell_run()`.

---

## 2. Lower-Level Design (LLD)

### A. Physical & Virtual Memory Map
| Address Range | Mapping / Privilege | Component & Purpose |
|---|---|---|
| `0x00000500` | Identity, `U=0` | `BootInfo` (`magic = 0x4F495254`, `count`, up to 32 `E820Entry` records) written by `stage2.asm` |
| `0x00007C00..0x00007DFF` | Identity, `U=0` | `stage1.bin` (`512` B MBR ending in `0xAA55`) |
| `0x00007E00..0x00008DFF` | Identity, `U=0` | `stage2.bin` (`4,096` B real-mode + PM transition loader) |
| `0x00010000..0x0007FFFF` | Low RAM | Stage 2 temporary kernel load buffer (`MAX_KERNEL_BYTES = 458,752` B) |
| `0x000B8000..0x000B8FA0` | Identity, `U=0` | `80×25` VGA text framebuffer (used in CLI / Panic / fallback) |
| `0x00100000+` | Kernel Identity | `.text.entry`, `.text`, 4 KB-aligned **`.user_text` (`U=1` R/O)**, `.rodata`, `.data`, `.bss` |
| `__kernel_end` .. `+16 MB` | Kernel Identity (`U=0`) | First-fit heap (`kmalloc`/`kfree`), followed by 4 KB **PMM frame bitmap** & page frames |
| `0x40000000+` | `U=1, RW` (`guard -4 KB`) | Ring-3 task user stacks (1 unmapped 4 KB guard page below each 4 KB R/W stack) |
| `0x50000000..0x503FFFFF` | `U=1` per-process `CR3` | Isolated `ELF32` `PT_LOAD` user virtual address space (`elf.cpp`) |
| `0xE0000000+` | `U=0, RW` (`guard -4 KB`) | Ring-0 task kernel stacks (`4 KB` unmapped guard page beneath each stack) |
| `0xF0000000+` | Linear `MMIO` (`U=0, RW`) | Bochs VBE `1024×768×32` hardware LFB (`3 MB`), followed at `0xF1000000+` by RAM backbuffer + `e1000` PCI MMIO BAR |

### B. GDT, TSS, IDT & Syscall Dispatcher (`kernel/arch/`)
- **GDT Selectors (`gdt.asm`):** `0x08` Kernel Code (`DPL=0`), `0x10` Kernel Data (`DPL=0`), `0x1B` User Code (`DPL=3`), `0x23` User Data (`DPL=3`), `0x28` 32-bit TSS (`esp0` updated on every task switch via `tss_set_stack()`).
- **IDT Vectors (`interrupts.asm`, `interrupts.cpp`):**
  - `0..31`: CPU Exceptions. If `frame->cs & 3` (Ring 3), log fault with `CR2` on `#PF` and call `task_exit_current()` (kernel survives). If Ring 0, halt via `panic()` (`panic.cpp`).
  - `32..47`: Remapped 8259 PIC (`IRQ 0` PIT 100 Hz -> `task_on_tick()`, `IRQ 1` PS/2 Keyboard `0x60`, `IRQ 12` PS/2 Mouse `0x60`). PIC EOI is acknowledged **before** `task_on_tick()` so task switches never stall IRQs.
  - `0x80` (`DPL=3`): Syscall Trap (`syscall.cpp`):
    - `1` (`SYS_WRITE`), `2` (`SYS_SLEEP`, capped at `60s`), `3` (`SYS_EXIT`), `4` (`SYS_GETPID`), `5` (`SYS_TICKS`), `6` (`SYS_READ_FILE`, validates path+buffer via `vmm_is_user_accessible()` & `fs_can_read()`), `7` (`SYS_TIME`).
- **Compiler Stack Guard (`Makefile`, `panic.cpp`):** Built with `-fstack-protector-strong`; stack smashes jump to `__stack_chk_fail()` → kernel panic. `.user_text` functions carry `[[gnu::no_stack_protector]]` so Ring-3 does not dereference Ring-0 `__stack_chk_guard`.

### C. Persistent Filesystem Layout (`TRFS v2` on Primary IDE ATA PIO `0x1F0`)
```text
Disk LBA 0..8         : Stage 1 + Stage 2 Bootloader
Disk LBA 9..~340      : Kernel Binary (padded inside 2 MB disk image)
Disk LBA 1000        : Integrity manifest "TRMF" (SHA-256 of stage 2 sectors + kernel read-only region), written by tools/manifest.py
Disk LBA 1024         : TRFS v2 Superblock (magic "TRFS", version 2, entry count, sync CRC/seq)
Disk LBA 1025..1034   : Directory Table (64 x DiskEntry: name[48], size, start_lba, is_dir, owner_uid, mode, mtime)
Disk LBA 1035..4095   : Contiguous 512-byte sector payloads (written sequentially with pre-write NoSpace check)
```
ACL permission check in `kernel/fs/ramfs.cpp`: `uid == 0` bypasses; else `owner_uid == uid` tests high nibble `(mode & (bit << 4))`, others test low nibble `(mode & bit)` (`FS_PERM_READ = 0x04`, `FS_PERM_WRITE = 0x02`). System files (`system/users.db`, `system/audit.log`) strictly use `FS_MODE_PRIVATE` (`0x60`).

### D. Networking Subsystem (`kernel/drivers/pci.cpp`, `e1000.cpp`, `kernel/net/net.cpp`)
- **NIC Initialization:** `pci_find_device(0x8086, 0x100E, &dev)` locates Intel `82540EM` (`e1000`), enables PCI Bus Mastering, identity-maps its MMIO BAR via `vmm_map()`, and allocates PMM DMA RX/TX descriptor rings.
- **Protocol Pipeline:** `net_init()` triggers `net_dhcp()` (UDP `68 -> 67` DISCOVER/REQUEST/ACK) configuring IP (`10.0.2.15`), Netmask, Gateway (`10.0.2.2`), and DNS (`10.0.2.3`). `net_http_get()` runs DNS UDP (`53`) → TCP 3-way handshake → `GET / HTTP/1.0` → HTML tag stripping into caller buffer (`HttpStatus::Ok` / `TlsUnsupported` for `https://`).

### E. Graphics, Input & GUI Composition (`fb.cpp`, `mouse.cpp`, `gfx.cpp`, `desktop.cpp`)
- **Double Buffering:** Drawing ops (`gfx_fill_rect`, `gfx_alpha_rect`, `gfx_draw_char`, `gfx_draw_icon`) write to 32-bit RAM `fb_backbuffer()` (`0xF1000000+`) respecting `clip_x0..clip_y1`. `fb_present()` blits dirty full frames to hardware VBE LFB (`0xF0000000+`).
- **Immediate-Mode UI Loop:** `render_scene()` draws wallpaper → icons → z-sorted windows (clipped per client rect) → taskbar → Start/Search/Notifications/Calendar/Context overlays → Lock overlay. Hover detection runs automatically via `ui_set_cursor(ms.x, ms.y)` in `render_all()` before `gfx_draw_cursor(ms.x, ms.y)`.

---

## 3. Component Interaction Flows

### Flow 1: User Clicks `sectest` Chip inside GUI Terminal
```text
QEMU PS/2 Mouse IRQ 12 -> mouse.cpp packet -> mouse_poll() -> desktop.cpp handle_mouse()
  -> top window hit (AppId::Terminal) -> apps_user.cpp click_terminal()
  -> term_exec_cmd("sectest"):
       1. Appends "admin@trios:/$ sectest\n" to 48-line circular buffer
       2. console_set_sink(term_sink) redirects kprintf() to GUI Terminal buffer
       3. shell_exec_line("sectest") -> commands_system.cpp cmd_sectest()
       4. Tests SHA-256 vector, csprng_bytes(), PBKDF2 login/lock/unlock, guest ACL denial, throttling
       5. console_set_sink(nullptr) restores VGA/serial sink
  -> render_all() + fb_present() paints updated Terminal window
```

### Flow 2: Taking a Live Desktop Screenshot (`TRFS v2` BMP + Image Viewer)
```text
Click Tray Camera Icon -> desktop_take_screenshot(path, cap):
  1. render_scene() renders crisp frame to backbuffer WITHOUT mouse cursor
  2. Downsamples 1024x768 BGRA -> 160x120 24bpp Windows BMP (57,654 B < 64 KB cap)
  3. fs_mkdir("shots") + fs_write("shots/shot_N.bmp", ...) -> ata_write() flushes to LBA 1024+
  4. desktop_notify("Screenshot Saved", path) + serial_line("desktop: screenshot ok\n")
  5. desktop_open_image_file(path) opens ImageViewer reading & scaling BMP 3x to 480x360
```

---

## 4. Internal Kernel & GUI API Reference (Exact Verified Signatures)

- **CPU & Locks (`cpu.h`):** `gdt_init()`, `tss_set_stack(esp0)`, `cpu_lock()`, `cpu_unlock(eflags)`, `InterruptLock lock;`, `cpu_wait()`, `cpu_halt()`, `cpu_read_cr2()`, `cpu_read_cr3()`
- **Memory (`pmm.h`, `vmm.h`, `heap.h`):** `pmm_alloc()`, `pmm_free(phys)`, `vmm_map(v, p, flags)`, `vmm_is_user_accessible(v, len)`, `vmm_create_user_directory()`, `kmalloc(sz)`, `kfree(ptr)`
- **Storage (`ata.h`, `ramfs.h`):** `ata_read(lba, buf)`, `ata_write(lba, buf)`, `fs_write(name, data, sz)`, `fs_write_as(..., uid, mode)`, `fs_append(...)`, `fs_remove(name)`, `fs_copy(src, dst)`, `fs_rename(src, dst)`, `fs_mkdir(p)`, `fs_rmdir(p)`, `fs_set_cwd(p)`, `fs_find(name)`, `fs_can_read(f)`, `fs_can_write(f)`
- **Security (`sha256.h`, `auth.h`):** `sha256()`, `hmac_sha256()`, `pbkdf2_sha256()`, `ct_equal()`, `csprng_seed()`, `csprng_bytes()`, `auth_login(user, pass, &wait)`, `auth_unlock()`, `auth_lock()`, `auth_logout()`, `auth_is_admin()`, `audit_log(ev, detail)`
- **Tasks & ELF (`task.h`, `elf.h`):** `task_start()`, `task_start_user()`, `task_start_user_elf()`, `task_kill(id)`, `task_sleep(ticks)`, `elf_exec(file, &tid)`
- **Networking (`net.h`, `e1000.h`):** `net_init()`, `net_poll()`, `net_dhcp()`, `net_ping(ip, &rtt)`, `net_dns_resolve(host, &ip)`, `net_http_get(url, out, cap, &len)`, `net_stats()`
- **Graphics & Desktop (`fb.h`, `gfx.h`, `desktop.h`, `rtc.h`, `audio.h`, `mouse.h`):** `fb_init()`, `fb_present()`, `gfx_theme()`, `gfx_set_dark()`, `gfx_set_accent()`, `gfx_set_wallpaper()`, `desktop_open_app(id)`, `desktop_open_editor_file(p)`, `desktop_open_image_file(p)`, `desktop_open_mypc_dir(p)`, `desktop_terminal_run(cmd)`, `desktop_take_screenshot()`, `desktop_notify(title, body)`
- **Observability (`kstat.h`):** global `kstats` counters (per-IRQ, syscalls, user faults, context switches, ticks/idle ticks, ATA reads/writes/errors, ACL denials, logins, firewall drops, FIM violations, Alex actions); `kstat_idle_wait(cpu_wait)` marks idle time for the CPU-load ratio. `pci_enumerate(out, cap)`.
- **Scheduling:** `task_set_priority(id, 1..4)` — priority = timer ticks per turn (weighted round-robin); `Task::parent`, `Task::start_tick`.
- **Integrity (`integrity.h`):** `integrity_boot()`, `integrity_verify()`, `integrity_last()`, `fim_baseline()` (admin), `fim_scan()`, `fim_last()`.
- **Firewall (`firewall.h`):** `fw_check(inbound, proto, ip, port)` (called by `send_ipv4`/`handle_ipv4`), `fw_add(rule)`, `fw_remove(i)`, `fw_set_enabled(b)` (admin, audited, persisted to `system/firewall.rules`), `fw_rule(i)`, `fw_events(out, cap)`, `fw_note_connect(ip, port)`, `fw_load()`.
- **Clipboard (`clipboard.h`):** `clip_copy(owner, text)` / `clip_paste(requester)` (focused app only), `clip_history_*`, `clip_set_retention(0|5|10)`, `clip_tick()` (30 s expiry of secret-looking text).
- **Desktop services (`desktop.h`):** `desktop_shortcut_*` (rebindable table), `desktop_key_name()`, `desktop_offer_drag(path)` → `app_drop(win, path)`, `desktop_focused_app()`, `desktop_autolock_minutes()`/`desktop_set_autolock_minutes()`, `boot_splash_begin/step/done/end()`, `audit_timeline(...)`.
- **Alex (`desktop.h`, `kernel/gui/assistant.cpp`):** `alex_tick()` polls `GET http://10.0.2.2:8765/next?user=` (400 ms online, 5 s offline); plan lines `ID=`, `PROVIDER=`, `STATE=`, `KEYS=`, `HEARD=`, `ACT=op:arg`, `SAY=`; result returned with `/ack?id=&ok=&res=`. Ops: `open_app`, `calc_seq`, `terminal_run` (read-only allowlist, else Allow/Deny), `mypc_open`, `browser_open`, `settings_display`, `screenshot`, `sys_status`, `lock_screen`. Host side: `tools/alex_bridge.py` (Gemini → Groq → local rules, Whisper STT, OS TTS).
- **Keyboard (`keyboard.h`):** `KEY_CTRL` / `KEY_ALT` flags OR-ed onto keys, `KEY_SUPER`.
