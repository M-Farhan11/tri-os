# TriOS Architecture (viva guide)

TriOS is a small 32-bit operating system for x86 PCs. It runs inside the QEMU emulator.
It is written in three languages, and each one does the job it is best at:

| Language | Where | Job, in one line |
|---|---|---|
| **Assembly (NASM)** | `boot/`, `kernel/arch/*.asm`, `asmlib/` | Talks to the CPU directly: booting, interrupts, paging, task switching, and the fastest inner loops |
| **C++17 (freestanding)** | `kernel/` | The real operating system: memory, drivers, files, security, network, scheduler, shell and desktop |
| **Python 3** | `tools/`, `tests/` | Runs **outside** TriOS on the host PC: the Alex AI bridge, the build-time integrity tool, and the automated tests |

"Freestanding" means the C++ has no standard library. There is no `printf`, `new`, `std::string` or
floating point. We wrote our own (`kprintf`, `kmalloc`, `shell_copy`, and so on).

---

## 1. The big picture

```mermaid
flowchart TB
    subgraph HOST["Host PC (Windows / Linux)"]
        PY["Python: tools/alex_bridge.py<br/>Alex AI bridge on 127.0.0.1:8765"]
        AI["Groq / Gemini cloud AI"]
        MIC["Microphone + speakers"]
        TEST["Python: tests/run_tests.py<br/>automated QEMU tests"]
    end

    subgraph QEMU["QEMU emulator (a virtual x86 PC)"]
        subgraph TRIOS["TriOS"]
            BOOT["Bootloader (Assembly)"]
            KERNEL["Kernel (C++ + Assembly)"]
            DESK["Desktop + apps (C++)"]
        end
        HW["Virtual hardware:<br/>screen, keyboard, mouse, disk, network card, timer"]
    end

    BOOT --> KERNEL --> DESK
    KERNEL <--> HW
    DESK -- "HTTP over virtual network<br/>10.0.2.2:8765" --> PY
    PY <--> AI
    PY <--> MIC
    TEST -- "keyboard, mouse, screenshots<br/>(QMP) + serial port" --> QEMU
```

**Key idea:** TriOS itself never holds an API key and never talks to the AI directly.
The Python bridge on the host does the AI work. TriOS only asks the bridge "is there anything for me to do?"
over a normal HTTP connection, through its own network driver.

---

## 2. The layers (bottom to top)

Each layer only uses the layers below it.

```mermaid
flowchart BT
    L1["1. Bootloader<br/>boot/stage1.asm, stage2.asm"]
    L2["2. CPU setup<br/>GDT, IDT, interrupts, Assembly toolkit<br/>kernel/arch, asmlib"]
    L3["3. Memory<br/>physical frames, paging, heap<br/>kernel/mm"]
    L4["4. Drivers<br/>timer, keyboard, mouse, screen, disk, network, clock, sound<br/>kernel/drivers"]
    L5["5. OS services<br/>files TRFS, users + security, network stack, scheduler<br/>kernel/fs, security, net, task"]
    L6["6. Shell + programs<br/>commands, ELF loader<br/>kernel/shell, kernel/task/elf.cpp"]
    L7["7. Desktop + apps + Alex<br/>kernel/gui"]
    L1 --> L2 --> L3 --> L4 --> L5 --> L6 --> L7
```

| Layer | What it does, in plain words | Main files |
|---|---|---|
| 1. Bootloader | The BIOS loads 512 bytes from the disk. That code loads a bigger loader, which reads the memory map, switches the CPU to 32-bit mode and jumps to the kernel | `boot/stage1.asm`, `boot/stage2.asm` |
| 2. CPU setup | Tells the CPU about code/data segments (GDT), where interrupt handlers are (IDT), and how to switch tasks | `kernel/arch/*.asm`, `interrupts.cpp` |
| 3. Memory | Tracks free 4 KB pages (bitmap), turns on paging so each program has its own address space, gives out heap memory | `kernel/mm/pmm.cpp`, `vmm.cpp`, `heap.cpp` |
| 4. Drivers | Code that talks to each virtual device through I/O ports or memory-mapped registers | `kernel/drivers/*.cpp` |
| 5. Services | Files with owners and permissions, passwords and audit log, TCP/IP networking, 100 Hz multitasking | `ramfs.cpp`, `auth.cpp`, `net.cpp`, `task.cpp` |
| 6. Shell | The command line (`ls`, `top`, `ping`, `bench`...) and loading user programs | `kernel/shell/*.cpp`, `elf.cpp` |
| 7. Desktop | Login screen, windows, taskbar, Start menu, 13 apps, and the Alex client | `kernel/gui/*.cpp` |

---

## 3. How the computer starts (boot sequence)

```mermaid
sequenceDiagram
    participant BIOS
    participant S1 as Stage 1 (512 B, Assembly)
    participant S2 as Stage 2 (Assembly)
    participant K as Kernel (C++)
    participant D as Desktop

    BIOS->>S1: load disk sector 0 to 0x7C00, run it
    S1->>S2: load stage 2 to 0x7E00, jump
    S2->>S2: read RAM map (E820), enable A20, load kernel
    S2->>S2: load GDT, set CR0.PE = 1 (protected mode)
    S2->>K: jump to _start (entry.asm) then kernel_main()
    K->>K: GDT/TSS, IDT, PIC, timer, keyboard, mouse
    K->>K: memory: PMM, paging (CR0.PG), heap
    K->>K: disk + TRFS, users, integrity check, PCI, network (DHCP)
    K->>D: desktop_run(): framebuffer 1024x768, login screen
```

- **Real mode to protected mode:** the BIOS starts the CPU in 16-bit "real mode". Stage 2 loads a GDT and sets bit 0 of `CR0` to enter 32-bit "protected mode". Only Assembly can do this.
- **Two run modes:** `make run` boots into the desktop. The tests boot into the text shell (QEMU passes `opt/trios=cli`). Typing `desktop` in the shell starts the desktop.

---

## 4. How Assembly, C++ and Python work side by side

### 4.1 Assembly and C++: the cdecl contract

C++ calls Assembly as normal functions. They agree on the **32-bit cdecl calling convention**:

1. The caller pushes arguments on the stack, right to left.
2. The result comes back in `eax` (or `edx:eax` for 64-bit values).
3. The Assembly function must keep `ebx`, `esi`, `edi` and `ebp` unchanged.
4. The caller removes the arguments from the stack.

```mermaid
flowchart LR
    subgraph CPP["C++ (kernel/gui/gfx.cpp)"]
        A["gfx_fill_rect(x, y, w, h, color)"]
    end
    subgraph H["kernel/include/asmlib.h"]
        B["extern C void asm_fill32(dst, color, count)"]
    end
    subgraph ASM["Assembly (asmlib/pixel.asm)"]
        C["asm_fill32:<br/>push edi<br/>mov edi, dst / eax, color / ecx, count<br/>rep stosd<br/>pop edi<br/>ret"]
    end
    A -->|"push args, call"| B --> C
    C -->|"ret (nothing in eax)"| A
```

**Where each side is used:**

| Assembly does | Because |
|---|---|
| Boot, 16 to 32-bit switch | C++ can not run in 16-bit real mode |
| `lgdt`, `lidt`, `ltr`, `mov cr0/cr3` | Special CPU instructions with no C++ equivalent |
| Interrupt entry stubs (`interrupts.asm`) | Must save every register exactly, then `iret` |
| Task switch (`switch.asm`) | Swaps the stack pointer between two tasks |
| `inb`/`outb` port I/O (`ports.asm`) | Devices are reached through I/O ports |
| `asmlib/`: `memcpy`, `memset`, `strlen`, `asm_fill32`, `asm_blend_row`, `asm_glyph_blit`, `asm_sha256_compress`, `asm_rdtsc`, `asm_cpuid` | Speed (`rep movsd`/`rep stosd`), and to show COAL skills; `bench` measures them against C |

| C++ does | Because |
|---|---|
| Everything with logic: scheduler, file system, TCP/IP, GUI, security | Easier to read, test and change than Assembly |

### 4.2 An interrupt: hardware, then Assembly, then C++

```mermaid
sequenceDiagram
    participant HW as Timer chip (PIT, 100 Hz)
    participant PIC as 8259 PIC
    participant STUB as interrupts.asm stub
    participant C as interrupts.cpp (C++)
    participant T as task.cpp scheduler
    HW->>PIC: IRQ 0
    PIC->>STUB: vector 32
    STUB->>STUB: pusha, save segments
    STUB->>C: call interrupt_handler(frame)
    C->>PIC: send EOI (end of interrupt) first
    C->>T: task_on_tick(): count ticks, maybe switch task
    T->>T: task_switch (switch.asm) if time slice used up
    C-->>STUB: return
    STUB->>STUB: popa, iret
```

### 4.3 A user program asks the kernel for help (system call)

Ring 3 is "user mode": programs there can not touch hardware. They use `int 0x80`:

```mermaid
sequenceDiagram
    participant U as User program (Ring 3)
    participant CPU
    participant K as syscall.cpp (Ring 0)
    U->>CPU: eax = 1 (SYS_WRITE), ebx = text, int 0x80
    CPU->>K: switch to Ring 0 stack (from TSS), call handler
    K->>K: check pointer with vmm_is_user_accessible()
    K->>K: print text
    K-->>U: iret back to Ring 3, result in eax
```

System calls: `1 write`, `2 sleep`, `3 exit`, `4 getpid`, `5 ticks`, `6 read_file` (checks file permission), `7 time`.
A bad pointer or a crash in Ring 3 only kills that program, not the kernel.

### 4.4 C++ and Python: talking over HTTP

Python never runs inside TriOS. The two talk over the virtual network:

```mermaid
flowchart LR
    subgraph G["TriOS guest (C++)"]
        A1["assistant.cpp<br/>Alex client"]
        N["net.cpp<br/>TCP/IP stack"]
        E["e1000.cpp<br/>network card driver"]
    end
    subgraph Q["QEMU user network"]
        S["10.0.2.2 = host PC"]
    end
    subgraph P["Host (Python)"]
        BR["alex_bridge.py<br/>HTTP server on 127.0.0.1:8765"]
    end
    A1 --> N --> E --> S --> BR
    BR -- "plain text reply: ACT=..., SAY=..." --> A1
```

The messages are short lines of text, so the C++ side needs no JSON parser:

```text
Guest asks:   GET /next?user=admin&ctx=focus=calc;wins=calc*;cpu=12;mem=30
Bridge says:  ID=7
              ACT=open_app:calc
              ACT=calc_seq:C2+2=
              SAY={user}, the answer is {result}.
Guest replies: GET /ack?id=7&ok=1&res=4
```

### 4.5 Python and QEMU: the tests and screen vision

- `tests/run_tests.py` starts QEMU, types into the serial port, sends key presses and mouse clicks through **QMP** (QEMU's control socket), and takes screenshots to check pixels.
- When you ask Alex "what's on my screen?", the bridge asks QEMU for a screenshot through QMP on `127.0.0.1:4444`, then sends it to Gemini.
- `tools/manifest.py` runs at build time. It writes SHA-256 hashes of the bootloader and kernel to the disk, so TriOS can check at boot that its own code was not changed.

---

## 5. Memory map

```mermaid
flowchart TB
    A["0x00000500 boot info + RAM map (from stage 2)"]
    B["0x00007C00 stage 1 / 0x7E00 stage 2"]
    C["0x000B8000 VGA text screen (CLI mode)"]
    D["0x00100000 kernel code + data (1 MB mark)"]
    E["after kernel: heap, then page-frame bitmap"]
    F["0x40000000 user stacks (Ring 3) with guard pages"]
    G["0x50000000 ELF user programs (own page table each)"]
    H["0xE0000000 kernel stacks with guard pages"]
    I["0xF0000000 screen memory (VBE, 3 MB) + back buffer + network card registers"]
    A --> B --> C --> D --> E --> F --> G --> H --> I
```

- **Guard page:** an unmapped 4 KB page below every stack. If a stack overflows, the CPU raises a page fault at once instead of silently corrupting memory.
- **Paging:** two-level page tables (`CR3` points to the page directory). Each ELF program gets its own directory, so programs can not see each other.

---

## 6. Disk layout (TRFS v2, our own file system)

```text
Sector 0..8       bootloader (stage 1 + stage 2)
Sector 9..        kernel
Sector 1000       integrity manifest "TRMF" (SHA-256 hashes, written by tools/manifest.py)
Sector 1024       TRFS superblock (magic "TRFS", version 2)
Sector 1025-1034  directory table: 64 entries (name, size, start, folder?, owner, permissions, time)
Sector 1035..     file contents
```

Every file has an owner and permission bits (like Linux `rw-r-----`). The `admin` user (uid 0) can read everything.
`system/users.db` and `system/audit.log` are private to admin.

---

## 7. The desktop: how a frame is drawn

```mermaid
flowchart LR
    EV["Input: keyboard IRQ 1, mouse IRQ 12"] --> LOOP["desktop.cpp main loop"]
    T["Timer + Alex poll"] --> LOOP
    LOOP -->|"plain mouse move"| CUR["move_cursor_only():<br/>restore old 10x15 patch, draw cursor"]
    LOOP -->|"anything changed"| R["render_scene() into RAM back buffer<br/>wallpaper, icons, windows, taskbar, menus"]
    R --> P["fb_present(): copy 3 MB to screen memory<br/>(rep movsd)"]
    CUR --> SCR["Screen"]
    P --> SCR
```

- **Double buffering:** everything is drawn into a RAM copy first, then copied to the screen in one go, so you never see half-drawn windows.
- **Speed tricks:** an idle desktop redraws once a second (idle CPU went from about 55% to about 14%). A plain mouse move only repaints the cursor.
- **Design rules:** all colors, fonts and sizes come from `design.md` and `kernel/gui/ui.h`.

---

## 8. Where Alex lives

```mermaid
flowchart TB
    subgraph TRIOS["Inside TriOS (C++)"]
        W["Alex window + taskbar pill<br/>assistant.cpp"]
        RA["run_action(): allowlisted ops<br/>open_app, window, app_tab, query,<br/>calc_seq, type_text, copy_from, notify, shell..."]
        SVC["Desktop services<br/>desktop.cpp, apps_*.cpp, diagnostics.cpp"]
        AUD["audit log + Allow/Deny bar"]
    end
    subgraph BRIDGE["On the host (Python)"]
        FR["fast_route: exact commands, no AI"]
        RT["Router: Groq, then Gemini, then local rules"]
        VAL["validate plan: allowlist + argument checks"]
        BOPS["bridge-only ops: look (screen vision), remind (timers)"]
        VOICE["speech-to-text + text-to-speech"]
    end
    W -- "poll /next with screen context" --> FR
    FR --> VAL
    RT --> VAL
    VAL --> BOPS
    VAL -- "plan" --> RA
    RA --> SVC
    RA --> AUD
    RA -- "/ack result" --> VOICE
```

**Guardrails, checked on both sides:** only allowlisted actions run; every argument is checked for type and length;
state-changing shell commands need the user's Allow click; everything is audited; nothing runs while the screen is locked;
screen vision is refused before sign-in (the login screen shows demo passwords).

The full request journey is in [userflow.md](userflow.md).

---

## 9. Quick viva answers

| Question | Short answer |
|---|---|
| Why Assembly at all? | Booting, mode switching, interrupts, paging and task switching need special CPU instructions. We also wrote hot loops (`rep stosd` fills, SHA-256, glyph drawing) in Assembly and measured them with `bench` |
| How does C++ call Assembly? | 32-bit cdecl: arguments on the stack, result in `eax`, keep `ebx/esi/edi/ebp`, declared `extern "C"` |
| Why no C++ standard library? | There is no OS under us to provide it. We use `-ffreestanding` and wrote our own helpers |
| Why no floating point? | The kernel does not save FPU/SSE registers on task switch, so we build with `-mgeneral-regs-only` |
| How does multitasking work? | The timer fires 100 times a second; `task_on_tick()` picks the next task and `switch.asm` swaps stacks |
| How is a user program isolated? | Ring 3 + its own page directory + guard pages; syscalls check every pointer |
| Where is the AI key? | Only in the host's `.env`, read by the Python bridge. Never in TriOS, the disk image or git |
| How does TriOS reach the bridge? | Its own e1000 driver and TCP/IP stack send HTTP to `10.0.2.2:8765`, which QEMU maps to the host |
