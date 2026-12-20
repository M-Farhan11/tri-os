# TriOS Contributions (viva guide)

Four people built TriOS. This file lists **who built what**, taken from the git history of `main`
(`git log --author=<name>`). Each person should be ready to explain their own parts in the viva.

| Member | GitHub | Role | Commits on `main` (no merges) |
|---|---|---|---|
| **Muhammad Farhan Bhatti** | `M-Farhan11` | Project lead: built the first complete version (v1.0.0) | 29 (plus 12 pull-request merges) |
| **Hamza Ali** | | Desktop OS: paging, user mode, disk file system, security, network, the GUI and the Windows 11 look | 12 |
| **Muhammad Akif Naveed** | `AkifNaveed12` | Alex AI assistant, V3 security + diagnostics, Assembly performance, shell tools | 49 |
| **Haider** | `Haider919` | Process synchronization and CPU scheduling | 8 (plus 8 pull-request merges) |

Counts are from `git shortlog -sn --no-merges main` at the time of writing.

```mermaid
timeline
    title How TriOS was built
    v1.0.0 (Farhan) : Bootloader : GDT, IDT, panic : VGA, serial, timer, keyboard : Shell : Assembly toolkit : Heap : RAM file system : Multitasking : CI tests
    Desktop OS (Hamza) : Paging + guard pages : Ring 3 + ELF32 : TRFS v2 on disk : Users + PBKDF2 : Network stack : Framebuffer GUI + 11 apps
    V3 + Alex (Akif) : Alex voice assistant + bridge : Diagnostics app : Measured boot, FIM, firewall : Virtual desktops, clipboard, snapping
    Windows 11 UI (Hamza) : Centered taskbar + Start : This PC Explorer : Settings Home : Browser + HTTPS gateway
    Alex v2 + COAL (Akif) : Window, tab and query control : Speed - fast path, kept-alive HTTPS : Assembly - bench, SHA-256, blits, disasm : Vision, reminders, dictation, alerts : Shell tools
    Sync + scheduling (Haider) : Blocked state : Counting semaphores : Producer-consumer : sem command : sched simulator - 6 algorithms : Task Manager Sync tab
```

```mermaid
flowchart TB
    subgraph F["Farhan: foundation (v1.0.0)"]
        F1["boot/ stage1 + stage2"]
        F2["kernel/arch: GDT, IDT, interrupts, panic, ports"]
        F3["drivers: VGA, serial, timer, keyboard"]
        F4["asmlib: memory, string, math, cpu"]
        F5["shell + commands, heap, RAM fs, multitasking"]
        F6["Makefile, setup script, CI, QEMU tests"]
    end
    subgraph H["Hamza: desktop OS + UI"]
        H1["paging, PMM, Ring 3, syscalls, ELF32"]
        H2["TRFS v2, ATA, users + PBKDF2, audit"]
        H3["e1000, PCI, TCP/IP, mouse, framebuffer, RTC, audio"]
        H4["GUI: desktop, 11 apps, design.md"]
        H5["Windows 11 shell, Explorer, Browser, web gateway"]
    end
    subgraph A["Akif: Alex + V3 + COAL performance"]
        A1["Alex: assistant.cpp + alex_bridge.py"]
        A2["Diagnostics, Security Center, measured boot, FIM, firewall"]
        A3["Assembly: rdtsc, bench, fill32, blend, glyph, SHA-256, disasm"]
        A4["Rendering speed: idle redraw, cursor fast path"]
        A5["Shell: top, sysinfo, win, head, tail, wc, find, alex"]
    end
    subgraph D["Haider: synchronization + scheduling"]
        D1["task.cpp: Blocked state, task_block, task_unblock, on_kill"]
        D2["sem.cpp: counting semaphores, FIFO wake-up"]
        D3["prodcons.cpp: bounded buffer, kill cleanup"]
        D4["Shell: sem, semtest, sched (FCFS, SJF, SRTF, RR, Priority)"]
        D5["Task Manager Sync tab + Alex tab routing"]
    end
    F --> H --> A --> D
```

---

## 1. Muhammad Farhan Bhatti (`M-Farhan11`): project lead, v1.0.0

Farhan built the first working OS from an empty repository, one feature per pull request.

| Area | What he built | Files |
|---|---|---|
| Project setup | README, `CLAUDE.md`, docs, build system, Windows setup script | `Makefile`, `scripts/setup.ps1` |
| Bootloader | Two-stage BIOS bootloader and kernel entry stub; later the boot logo and progress bar | `boot/stage1.asm`, `boot/stage2.asm`, `kernel/arch/entry.asm` |
| Testing + CI | QEMU boot test and the GitHub Actions workflow | `tests/run_tests.py`, `.github/` |
| CPU setup | GDT, IDT, interrupt stubs, panic screen | `kernel/arch/gdt.asm`, `interrupts.asm`, `panic.cpp` |
| First drivers | VGA text, serial port, `kprintf`, timer, keyboard | `kernel/drivers/vga.cpp`, `serial.cpp`, `timer.cpp`, `keyboard.cpp` |
| Assembly toolkit | Memory routines, port I/O, string routines, math with overflow checks, CPUID and register dump | `asmlib/memory.asm`, `string.asm`, `math.asm`, `cpu.asm`, `kernel/arch/ports.asm` |
| Shell | Command line with history; `calc`, `cpuid`, `regs`, `strlen`; `mem`, `hexdump`, `memtest`; `ls`, `cat`, `write`, `append`, `rm` | `kernel/shell/` |
| Memory | Heap allocator sized from the BIOS memory map | `kernel/mm/heap.cpp` |
| File system | The first RAM file system | `kernel/fs/ramfs.cpp` |
| Multitasking | Preemptive scheduler with `ps`, `start`, `kill` | `kernel/task/task.cpp`, `kernel/arch/switch.asm` |
| Release | Version 1.0.0, screenshots, team page, usage guide, onboarding tasks for Hamza | `docs/` |

**Viva topics for Farhan:** real mode to protected mode, the boot sector and `0xAA55`, the GDT and IDT, how an interrupt
reaches C++, cdecl, the heap, how the scheduler switches tasks.

---

## 2. Hamza Ali: desktop OS and Windows 11 UI

Hamza turned the text-mode v1 into a full desktop operating system, then gave it the Windows 11 look.

| Area | What he built | Files |
|---|---|---|
| Paging + protection | 4 KB page-frame bitmap, two-level paging, guard pages, Ring 3, TSS | `kernel/mm/pmm.cpp`, `vmm.cpp`, `kernel/arch/paging.asm` |
| Programs | `int 0x80` system calls, per-process ELF32 loader | `kernel/arch/syscall.cpp`, `kernel/task/elf.cpp` |
| Disk file system | ATA PIO driver, TRFS v2 with folders, owners and permissions | `kernel/drivers/ata.cpp`, `kernel/fs/ramfs.cpp` |
| Security | SHA-256, HMAC, PBKDF2 passwords, random numbers, login, lock, audit log | `kernel/security/auth.cpp`, `sha256.cpp` |
| Network | PCI, e1000 network card, Ethernet/ARP/IPv4/ICMP/DHCP/UDP/DNS/TCP/HTTP | `kernel/drivers/pci.cpp`, `e1000.cpp`, `kernel/net/net.cpp` |
| More drivers | Mouse, Bochs VBE framebuffer, CMOS clock, PC speaker | `mouse.cpp`, `fb.cpp`, `rtc.cpp`, `audio.cpp` |
| GUI | Font, graphics, widgets, desktop, login/lock, taskbar, 11 apps, Image Viewer, screenshots | `kernel/gui/` |
| Hardening | OS hardening pass, 34/34 tests at the time, first viva guide | `docs/viva.md` |
| Design system | `design.md` as the single source of truth for all UI, enforced in `CLAUDE.md` | `design.md`, `kernel/gui/ui.h` |
| Windows 11 UI | Centered taskbar, Start menu, Settings Home dashboard, dark tokens | `desktop.cpp`, `apps_sys.cpp` |
| Apps | This PC Explorer with drives and tabs, readable HTTP/HTML Browser | `apps_user.cpp` |
| Speed | 32-bit `rep movsd` / `rep stosd` blits for the screen | `asmlib/memory.asm` (`fast_blit_rgba32`) |
| Web gateway | Browser HTTPS pages through the host bridge (`/web`) | `tools/alex_bridge.py` |
| Docs | Handoff, context, architecture, setup and dependency guides | `HANDOFF.md`, `architecture.md`, `DEPENDENCIES.md` |

**Viva topics for Hamza:** paging and `CR3`, guard pages, Ring 0 vs Ring 3, system calls, the ELF loader, TRFS layout
and permissions, PBKDF2, the TCP handshake, double buffering, the design system.

---

## 3. Muhammad Akif Naveed (`AkifNaveed12`): Alex, V3 and COAL performance

Akif built the Alex AI assistant, the V3 security and diagnostics features, and the Assembly performance work.

### 3.1 V3 (one large feature release)

| Area | What he built | Files |
|---|---|---|
| Alex v1 | Host bridge with Groq, then Gemini, then local rules; Whisper speech-to-text; wake word and push-to-talk; text-to-speech; guest client with allowlisted actions, Allow/Deny approval, audit, refusal while locked | `tools/alex_bridge.py`, `kernel/gui/assistant.cpp` |
| Diagnostics | System Diagnostics app backed by live kernel counters | `kernel/gui/diagnostics.cpp`, `kernel/include/kstat.h` |
| Security | Measured boot manifest, runtime kernel check, file integrity monitoring, stateless firewall, Security Center rewrite, idle auto-lock | `tools/manifest.py`, `kernel/security/integrity.cpp`, `kernel/net/firewall.cpp` |
| Scheduler | Priority scheduling (`nice`) | `kernel/task/task.cpp` |
| Desktop | Boot splash driven by real init stages, rebindable shortcuts, window snapping, 4 virtual desktops, clipboard history with privacy rules, drag and drop | `bootsplash.cpp`, `desktop.cpp`, `clipboard.cpp` |
| Fixes | TCP source port reuse, calculator chaining, fast failure for offline hosts | `net.cpp`, `apps_user.cpp` |
| Docs | `SECURITY.md`, `TESTING.md`, `ROADMAP.md`, `CONTRIBUTING.md`, key setup guide | root docs |

### 3.2 Alex v2 (one commit per feature)

| Feature | Files |
|---|---|
| Window control (close, minimize, maximize, snap, focus) and desktop switching | `desktop.cpp`, `assistant.cpp` |
| App tab navigation ("open the network tab") | `apps_sys.cpp`, `diagnostics.cpp` |
| Live system queries (CPU, memory, disk, network, tasks, uptime, windows, security) | `diagnostics.cpp` (`diag_query`) |
| Screen context on every poll, six-turn memory, natural spoken answers | `assistant.cpp`, `alex_bridge.py` |
| Speed: instant exact commands, kept-alive HTTPS (2-6 s to 0.3-0.5 s), 100 ms polling while busy, speaking early | `alex_bridge.py`, `assistant.cpp` |
| Screen vision through QMP screenshots | `alex_bridge.py`, `Makefile` |
| Reminders, dictation, copy to clipboard, spoken security alerts, `alex` Terminal command | `assistant.cpp`, `apps_user.cpp`, `commands_system.cpp` |

### 3.3 Assembly and performance (the COAL part)

| Feature | Files |
|---|---|
| `asm_rdtsc` and the `bench` command (Assembly vs C, in CPU cycles) | `asmlib/cpu.asm`, `kernel/shell/commands_asm.cpp` |
| `asm_fill32` (`rep stosd`), `asm_blend_row` (packed alpha blend), `asm_glyph_blit` (carry-flag text drawing) | `asmlib/pixel.asm` |
| SHA-256 compression function in Assembly | `asmlib/sha256.asm` |
| Extended `cpuid` (brand, model, cache, hypervisor) | `commands_asm.cpp` |
| `disasm`: x86 disassembler, checked against `llvm-objdump` over 84,904 instructions | `kernel/shell/disasm.cpp` |
| Desktop speed: idle redraw once a second (idle CPU 55% to 14%), cursor-only repaint | `desktop.cpp`, `gfx.cpp` |

### 3.4 Shell tools and fixes

| Item | Files |
|---|---|
| `top`, `sysinfo`, `win`; `head`, `tail`, `wc`, `find` | `commands_system.cpp`, `commands_files.cpp` |
| Fix: `grep` ignored file permissions | `commands_files.cpp` |
| Fix: CPU accounting charged idle time to the shell | `kernel/task/task.cpp` |
| Fix: web gateway now checks every redirect and connects to the checked address | `tools/alex_bridge.py` |
| Merged Hamza's Windows 11 UI with the Alex v2 work and checked Alex on the new UI (37/37 tests) | merge commit |

**Viva topics for Akif:** how a request travels through Alex, the guardrails, why keys stay on the host,
the wire protocol, `rep stosd` and the carry-flag glyph trick, SHA-256 in Assembly, how `bench` measures cycles,
how `disasm` decodes an instruction, why the dirty-region idea was dropped (QEMU made reading the frame as slow as copying it).

---

## 4. Haider: process synchronization and scheduling

Haider added blocking synchronization to the scheduler, a producer-consumer demo on top of it, and a CPU
scheduling simulator, one feature per pull request (#22 to #29).

| Area | What he built | Files |
|---|---|---|
| Blocked state | `TaskState::Blocked`, `task_block()` and `task_unblock()`; the scheduler skips blocked tasks, the shell can never block; `ps`, `top` and Task Manager show "blocked" | `kernel/task/task.cpp`, `kernel/include/task.h` |
| Counting semaphores | `sem_wait` blocks instead of busy waiting, `sem_signal` passes the permit straight to the oldest waiter (FIFO); killed or reused waiter slots are skipped; `semtest` self-test | `kernel/task/sem.cpp`, `kernel/include/sem.h` |
| Producer-consumer | Bounded buffer of 5 slots with `empty`, `full` and `mutex`; `start producer` / `start consumer`; an `on_kill` hook gives back the mutex and permits a killed task held, so the other side never deadlocks | `kernel/task/prodcons.cpp`, `task.cpp` (`task_set_on_kill`) |
| `sem` command | Buffer, semaphore values, waiting tasks and counters from one interrupts-off snapshot | `kernel/shell/commands_tasks.cpp` |
| Scheduling simulator | `sched demo` / `sched a:b:p ... [q=N]`: FCFS, SJF, SRTF, Round Robin, Priority (non-preemptive and preemptive) with Gantt charts, turnaround and waiting times, a summary table and the best algorithm; integer math only | `kernel/shell/commands_sched.cpp` |
| Task Manager Sync tab | Live buffer slots, semaphore table, task states and Start/Stop buttons, following `design.md` | `kernel/gui/apps_sys.cpp` |
| Alex | "open the sync tab in task manager" through the `app_tab` service | `tools/alex_bridge.py`, `apps_sys.cpp` |
| Tests | `test_semaphores`, `test_producer_consumer_tasks`, `test_sched_fcfs_sjf`, `test_sched_rr_priority`, `test_sched_preemptive`, `test_desktop_taskmgr_sync_tab`, bridge routing checks | `tests/run_tests.py`, `tools/test_alex_bridge.py` |

**Viva topics for Haider:** blocking vs busy waiting; the lost wake-up and why `sem_wait` turns interrupts off
between checking the value and blocking; what `empty`, `full` and `mutex` protect and the deadlock when the two
waits are swapped; killed waiters, stale queue entries and the `on_kill` cleanup; turnaround = completion - arrival
and waiting = turnaround - burst; the convoy effect in FCFS; starvation in SJF and Priority, and aging as the fix;
preemptive vs non-preemptive; how the quantum size trades response time against switching overhead; why the real
TriOS scheduler is round robin (fair, no burst times needed, simple to make preemptive with the 100 Hz timer).

---

## 5. How the team worked

```mermaid
flowchart LR
    B["Branch: feat/..., fix/..., docs/..."] --> C["Small commits, one feature each"]
    C --> P["Pull request"]
    P --> CI["GitHub Actions:<br/>build with 0 warnings + all QEMU tests"]
    CI -->|"pass"| M["Merge into main"]
    CI -->|"fail"| C
```

Rules everyone followed: `main` always builds with 0 warnings and passes every test; no force-pushes;
UI only from `design.md`; API keys never committed.
