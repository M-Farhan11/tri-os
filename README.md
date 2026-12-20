# TriOS

A 32-bit x86 desktop operating system and kernel built for **Computer Organization and Assembly Language (COAL)** using **NASM Assembly** at the hardware/boot layer and **freestanding C++17** on top.

TriOS boots via a custom two-stage BIOS bootloader into a protected-mode, paged kernel with Ring-3 `ELF32` multitasking, persistent `TRFS v2` disk storage, PBKDF2-SHA256 authentication, Intel `e1000` TCP/IPv4 networking, and a **1024×768×32 Graphical Desktop Environment** with 11 native applications & Screenshot Utility (plus a dual-mode serial CLI shell).

![TriOS boot screen](docs/images/boot.png)
![TriOS shell](docs/images/shell.png)
![Background tasks](docs/images/tasks.png)
![Task Manager Sync tab: producer-consumer buffer and semaphores](docs/images/sync_tab.png)

---

##How to Test Alex Right Now (Two PowerShell Windows)

###Terminal 1 — Start the Host Voice/LLM Bridge:

##powershell
>cd "D:\CUIWAH\5th sem\COL\semester project\tri-os"
>python tools/alex_bridge.py --wake

(Or run python tools/alex_bridge.py without --wake if you prefer pressing Enter to talk or typing commands directly.)

###Terminal 2 — Boot TriOS Desktop OS in QEMU:

#powershell
>cd "D:\CUIWAH\5th sem\COL\semester project\tri-os"
>"C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'

## Starting Terminal Commands

### Option 1: Windows PowerShell (from the repository folder)
> TriOS's `Makefile` uses POSIX build tools (`cat`, `wc`, `tail`, `od`, `tr`, `truncate`) and the UCRT64 cross-target toolchain (`clang++ --target=i686-elf`). Run `make` through MSYS2 Bash from PowerShell:

```powershell
# Build TriOS and launch the Desktop OS in QEMU
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'

# Build only (produces build/trios.img)
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make clean && make'

# Run all 43 automated QEMU tests (headless)
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make test'
```

### Option 2: MSYS2 UCRT64 Terminal or Ubuntu / WSL Terminal
Always quote the directory path if it contains spaces:

```bash
cd "/d/CUIWAH/5th sem/COL/semester project/tri-os"   # Windows MSYS2 UCRT64 path (adjust for Linux/WSL)
make run
```

---

## Required Dependencies

Every tool below is required to assemble, compile, link, package, boot, and test TriOS (`requirements.txt` lists programs, **not** Python `pip` packages):

| Dependency | Package / Tool | Why TriOS Needs It |
|---|---|---|
| **Assembler** | `nasm` | Assembles 16-bit bootloader (`boot/*.asm`) and 32-bit kernel/`asmlib` routines |
| **C++ Compiler** | `clang` (`clang++ --target=i686-elf`) | Freestanding 32-bit ELF compilation (do **not** use MSYS2 `g++`, which targets Windows PE) |
| **Linker** | `lld` (`ld.lld -m elf_i386`) | Links kernel + Assembly object files using `kernel/linker.ld` |
| **Binary Utility** | `llvm` / `llvm-tools` (`llvm-objcopy`) | Converts `build/kernel.elf` into flat binary `build/kernel.bin` |
| **Build Runner** | `make` + POSIX coreutils (`cat`, `wc`, `tail`, `od`, `tr`, `truncate`, `rm`) | Orchestrates compilation, boot-sector checks, and 2 MB image creation |
| **Emulator** | `qemu` (`qemu-system-i386`) | Emulates x86 CPU, Bochs VBE framebuffer (`1024x768x32`), PS/2 mouse/kbd, ATA IDE disk, RTC, PC Speaker, and `e1000` NIC |
| **Test Harness** | `python3` (standard library only) | Runs `tests/run_tests.py` over QEMU QMP sockets and serial logs |
| **Version Control** | `git` | Source control and team collaboration |

### Installation Instructions

#### Windows (MSYS2 UCRT64)
1. Install **Git** and **MSYS2** into the default `C:\msys64` folder:
   ```powershell
   winget install Git.Git
   winget install MSYS2.MSYS2
   ```
2. Run the automated setup script from the repository root in PowerShell:
   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
   ```
   *(Or open the **MSYS2 UCRT64** terminal and run manually:)*
   ```bash
   pacman -S --needed mingw-w64-ucrt-x86_64-{nasm,clang,lld,llvm-tools,qemu,python} make
   ```

#### Ubuntu / Debian / WSL
```bash
sudo apt update
sudo apt install -y git nasm clang lld llvm qemu-system-x86 make python3
```

---

## Build, Run & Test Targets

| Command | Effect |
|---|---|
| `make` | Compiles kernel (`build/kernel.bin`, max `458,752` B) and builds 2 MB raw image `build/trios.img` |
| `make run` | Boots `build/trios.img` in QEMU with serial logging (`stdio`) and `e1000` SLIRP networking (`-netdev user,id=n0 -device e1000,netdev=n0`) |
| `make test` | Runs all **43 automated QEMU + QMP tests** headless (boot, paging, Ring-3 syscalls, `ELF32`, `TRFS v2`, `e1000` DHCP/ping, CSPRNG/PBKDF2/ACL security, semaphores and producer-consumer, the scheduling simulator, and interactive GUI desktop flows) |
| `make debug` | Starts QEMU paused (`-s -S`) waiting for GDB on TCP port `1234` |
| `make clean` | Removes the `build/` output directory |

### Everything Needed to Run & Sign In
- **Default Login Accounts** (PBKDF2-HMAC-SHA256 salted hashes stored in `system/users.db`):
  - **Administrator:** username `admin` / password `trios`
  - **Standard User:** username `guest` / password `guest`
- **Desktop Environment & Apps:** Login/Lock screens, Desktop with draggable icons & context menu, corner-resizable windows with hover feedback, Taskbar (Start logo, Search, 5 pinned apps, active-window underline, Network/Volume/Screenshot/Notifications tray, RTC Clock & Calendar), **My PC** (Places sidebar, search, sort, copy/cut/paste, properties), **Terminal** (quick chips, colored prompt, Tab completion, scroll), **Browser** (`about:home` + plaintext `http://` via IPv4/DNS/TCP — HTTPS/TLS not yet integrated), **Settings** (11 tabs, 4 wallpapers incl. Ubuntu Sunset, 4 accent colors), **Task Manager** (Processes tab, plus a **Sync** tab that shows the producer-consumer buffer, semaphores and waiting tasks live, with Start/Stop buttons), **Security Center**, **App Manager**, **Text Editor**, **Calculator**, **Image Viewer** (24bpp BMP), **Screenshot Utility**, and **Recovery**.
- **Switching to CLI Mode Directly:**
  - From Desktop: sign in as `admin`, open **Recovery**, and click **Drop to CLI** (unauthenticated pre-login Recovery is read-only).
  - Or pass QEMU `fw_cfg`: `qemu-system-i386 -drive format=raw,file=build/trios.img -serial stdio -fw_cfg name=opt/trios,string=cli` (type `desktop` in CLI to return to the GUI).
- **Disk Image Persistence:** Files in `TRFS v2` persist inside `build/trios.img` starting at LBA `1024+` across reboots (`make clean` removes `build/trios.img`).

---

## CLI Shell Commands

| Group | Command | What it does |
|---|---|---|
| **System** | `help [command]` | List commands or explain one |
| | `clear`, `echo <text>`, `about` | Clear screen, print text, show version |
| | `color [text] [bg]`, `history`, `uptime` | Screen colors, command history, uptime ticks |
| | `dmesg`, `net`, `ping <ip\|host>` | Kernel diagnostic log, e1000 IP config, ICMP ping |
| | `desktop`, `sectest` | Launch GUI Desktop; run SHA-256/Auth/ACL self-test |
| | `reboot`, `halt`, `crash` | Restart, ACPI power off, trigger divide-by-zero panic |
| **Assembly** | `calc <a> <+ - * / %> <b>` | Signed 32-bit Assembly arithmetic with overflow detection |
| | `cpuid`, `regs`, `strlen <text>` | CPU vendor/features, live register snapshot, `REPNE SCASB` length |
| **Memory** | `mem`, `pages [vaddr]`, `memtest` | E820 map + PMM/CR3 stats, page-table lookup, heap allocator test |
| | `hexdump <address> [count]` | Inspect mapped virtual memory (`hexdump 0x7c00` shows boot sector) |
| **Files (`TRFS v2`)** | `ls`, `cat <file>`, `touch <file>`, `rm <file>` | List directory, print, create empty, delete |
| | `write <file> <text>`, `append <file> <text>` | Write or append persistent disk files |
| | `mkdir <dir>`, `rmdir <dir>`, `cd <dir>`, `pwd` | Hierarchical directories and navigation |
| | `cp <src> <dst>`, `mv <src> <dst>`, `grep <text> <file>` | Copy, move/rename, text search |
| | `chmod <mode> <path>`, `df` | Set octal-style hex ACL mode (`0x64`, `0x60`), show disk usage |
| **Tasks & ELF** | `ps`, `kill <id>`, `start <program>` | Task list, stop task, run kernel/Ring-3 demos (`clock`, `counter`, `countdown`, `producer`, `consumer`, `userdemo`, `userfault`) |
| | `nice <id> <1-4>` | Set a task's priority (timer ticks per turn) |
| | `mkelf <file>`, `exec <file>` | Create sample i386 `ELF32` binary and execute in isolated `CR3` |
| **Synchronization** | `sem` | Producer-consumer state: buffer slots, `empty`/`full`/`mutex` values and waiting tasks, produced/consumed counts |
| | `semtest` | Self-test of counting semaphores (blocking, FIFO wake-up, killed waiters) |
| **Scheduling** | `sched demo [q=N]`, `sched <arrival:burst:priority> ... [q=N]` | Simulate FCFS, SJF, SRTF, Round Robin and Priority (both kinds) with Gantt charts, turnaround/waiting times and the best average |

---

## Documentation

- [Idea & Scope](idea.md): Original vision, current coverage, and remaining virtual gaps
- [Technical Context](context.md): Core invariants, internal coupling, and safe extension recipes
- [Architecture (HLD & LLD)](architecture.md): Layering, memory/disk maps, IDT/GDT/syscalls, and internal APIs
- [Design System](design.md): Authoritative colors, themes, typography, pixel icons, window layout, and UI rules (enforced by `CLAUDE.md`)
- [AI Assistant ("Alex") Blueprint](ai_assistant.md): Gemini primary + Groq fallback voice agent roadmap
- [Dependencies & Teammate Setup](DEPENDENCIES.md): Copy-paste commands to install every dependency on a fresh PC
- [Developer Handoff](HANDOFF.md): Latest changes, build commands, verified tests, and known issues
- [Plan & Milestones](plan.md): Full project inventory, feature checkboxes, roadmap, and pending work
- [Technical Architecture](TECHNICAL_ARCHITECTURE.md) · [Security Audit](SECURITY_AUDIT.md) · [Testing Report](TESTING_REPORT.md)
- [Viva Guide](docs/viva.md) · [Setup & Build](SETUP_AND_BUILD.md) · [Usage](docs/usage.md) · [Current State](docs/current-state.md) · [Team](docs/team.md)
