# TriOS Project Idea, Vision & Delivery Status (`idea.md`)

---

## 1. The Original Idea & How It Evolved

### Phase A — Core COAL Academic Baseline (`v1.0.0` – `v1.1.0`)
The project started for our **Computer Organization and Assembly Language (COAL)** semester course with a strict philosophy documented in [docs/vision.md](docs/vision.md):
- Understand everything between **CPU power-on (`0x7C00`)** and an interactive prompt without hiding behind GRUB, Linux, or the C++ standard library.
- Keep **NASM x86 Assembly** at the lowest boundary (`boot/`, `kernel/arch/*.asm`, `asmlib/*.asm`) paired with **freestanding C++17** (`kernel/*.cpp`).
- Ship a real bootable 2 MB disk image running deterministically inside **QEMU (`qemu-system-i386`)** (`v1.1.0` achieved Stage 1/2 splash bootloader, IDT/PIC/PIT interrupts, heap, volatile RAMFS, 32-bit math/string assembly helpers, and 100 Hz preemptive multitasking).

### Phase B — Virtual Desktop Operating System Vision (Hamza Ali & Akif Naveed Directive)
Rather than stopping at a bare text prompt or faking a UI with HTML/Electron dashboards, we evolved the idea into a **self-contained, security-focused Virtual Desktop Operating System** modeled on the ergonomics of **Windows 11 and Ubuntu**, running completely inside virtual software (QEMU) without relying on custom physical PC hardware:
- **Zero-Simulation Rule:** Every OS subsystem (paging, Ring-3 syscalls, disk filesystem, password hashing, TCP/IP packet crafting, window composition) executes real x86 code inside the kernel.
- **Desktop OS Experience:** Animated splash → cryptographic Login Screen → Windows/Ubuntu-styled `1024×768×32` Desktop with Taskbar, Start Menu, Global Search, Notifications, Lock Screen, **My PC**, **Terminal**, **Browser**, **Settings**, **Task Manager**, **Security Center**, **App Manager**, **Text Editor**, **Calculator**, **Image Viewer**, **Screenshot Utility**, and **Recovery**.

### Phase C — Next Frontier: "Alex" Voice-Activated OS Agent (`ai_assistant.md`)
The next planned milestone (specified in [ai_assistant.md](ai_assistant.md)) adds a conversational voice AI assistant (**"Alex"**) using **Google Gemini** (primary) and **Groq** (automatic fallback) so users can speak commands naturally (*"Hey Alex, open Calculator, calculate 2 + 2"*) and hear spoken confirmation (*"Akif, 2 + 2 is equal to 4"*) while TriOS visibly opens and drives its native applications.

---

## 2. How Far We Have Implemented That Idea

| Layer | Planned Idea | Extent Implemented | Evidence / Verification |
|---|---|---|---|
| **1. Bare-Metal Boot & CPU** | 2-stage BIOS boot, E820, non-destructive A20, GDT + TSS, 256-vector IDT, stack canaries | **100%** | `boot/stage1.asm`, `stage2.asm`, `gdt.asm`, `interrupts.cpp`, `panic.cpp` (`-fstack-protector-strong`), `test_boot*` |
| **2. Memory & Isolation** | Physical 4 KB frame allocator, 2-level 32-bit paging (`CR0.PG`), unmapped stack guard pages, Ring-3 `ELF32`, `INT 0x80` syscalls | **95%** | `pmm.cpp`, `vmm.cpp`, `heap.cpp`, `elf.cpp`, `syscall.cpp` (7 syscalls incl. `SYS_READ_FILE`/`SYS_TIME`); only dynamic user-heap `sbrk`/IPC left |
| **3. Virtual Storage** | Replace volatile RAMFS with persistent hierarchical disk FS + UID/ACL permissions | **100%** | `ata.cpp` + `ramfs.cpp` (`TRFS v2` LBA `1024+`, 64 slots, folders, hex ACLs, `mtime`); `test_disk_persistence` + `test_fs_v2_folders` |
| **4. Security Architecture** | Real password hashing, CSPRNG salts, throttling, lock screen, audit log, isolated recovery | **95%** | `sha256.cpp` (`csprng_bytes`, FIPS SHA-256, PBKDF2-1000), `auth.cpp` (`FS_MODE_PRIVATE` `0x60`), pre-login Recovery lock (`SEC-11` fixed); demo passwords pre-seeded by choice |
| **5. Virtual Networking** | Real NIC driver (`e1000`), DHCP, DNS, ARP, ICMP, UDP, TCP HTTP client | **80%** | `pci.cpp`, `e1000.cpp`, `net.cpp` (`10.0.2.15` over QEMU SLIRP, `ping 10.0.2.2`, `net_http_get`); **HTTPS/TLS 1.2–1.3** not yet implemented |
| **6. Desktop & 11 Native Apps** | Full Windows/Ubuntu desktop workflow with hover states, window resize, BMP screenshots & core apps | **95%** | `fb.cpp`, `gfx.cpp`, `mouse.cpp`, `rtc.cpp`, `audio.cpp`, `desktop.cpp`, `apps_user.cpp`, `apps_sys.cpp`; QMP click & screendump tests pass (`34/34`) |
| **7. Voice AI ("Alex")** | Gemini primary + Groq fallback voice agent controlling apps & speaking back | **0% (Blueprint Ready)** | Fully specified in [ai_assistant.md](ai_assistant.md); awaiting implementation after this doc milestone |

---

## 3. What Is Pending & Current Issues

1. **AI Voice Assistant ("Alex" — Not Yet Built):** Needs the Host Voice Bridge (`STT + Gemini/Groq JSON Intent + TTS`) and the native `AppId::Assistant` / IPC command router inside TriOS (`ai_assistant.md`).
2. **TLS / HTTPS (`SEC-14`):** Browser fetches real `http://` pages via IPv4/TCP/DNS, while `https://` sites cannot connect because TLS 1.2/1.3 (`mbedTLS` / BearSSL + X.509 roots) is not built into the 32-bit kernel yet (`[HTTPS N/A]` warning shown transparently).
3. **Full Web Layout / JS Engine:** Browser renders stripped readable text rather than CSS/DOM/JavaScript (a Chromium-class engine exceeds 32-bit freestanding kernel scope).
4. **Input & Window Ergonomics:** Mouse supports 3-byte PS/2 packets (no wheel scroll events; apps provide keyboard arrows and `^`/`v` scroll buttons), keyboard uses US QWERTY without numpad digits, and windows resize via bottom-right corner grip rather than all 4 edges.
5. **Pre-Seeded Accounts:** `admin`/`trios` and `guest`/`guest` ship enabled for easy grading/testing instead of forcing an interactive OOBE password creation wizard on first boot.
6. **Virtual-Only Scope:** Verified deterministically inside QEMU (`qemu-system-i386`); bare-metal PC drivers (UEFI, AHCI SATA, USB HID/XHCI, ACPI, Intel HDA) are intentionally excluded.
