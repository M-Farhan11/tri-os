# TriOS Features (viva guide)

Every feature below exists in the code on `main` and is covered by the automated tests unless marked otherwise.
The "Show it" column says how to demonstrate it in the viva.

```mermaid
mindmap
  root((TriOS))
    Boot + CPU
      Two-stage bootloader
      Protected mode
      GDT, TSS, IDT
      Stack canaries
    Memory
      Page-frame bitmap
      Paging + guard pages
      Heap
    Tasks
      100 Hz preemptive scheduler
      Priorities
      Ring 3 programs
      ELF32 loader
      System calls
    Synchronization
      Blocked tasks
      Counting semaphores
      Producer-consumer
      Task Manager Sync tab
    Scheduling simulator
      FCFS, SJF, SRTF
      Round Robin
      Priority both kinds
      Gantt charts
    Drivers
      Screen, keyboard, mouse
      Disk, network card
      Clock, timer, speaker
    Files
      TRFS v2 on disk
      Folders, owners, permissions
    Security
      PBKDF2 passwords
      Lock screen + throttling
      Audit log
      Measured boot + FIM
      Firewall
    Network
      DHCP, DNS, ARP
      ICMP ping
      TCP + HTTP
    Desktop
      Windows 11 style shell
      13 apps
      4 virtual desktops
      Clipboard, snapping
    Alex AI
      Voice + typed
      Controls apps + windows
      Live system answers
      Screen vision
      Reminders, dictation
      Security alerts
    Assembly toolkit
      Fast fills + copies
      SHA-256
      bench, cpuid, disasm
```

---

## 1. Boot and CPU

| Feature | What it means | Show it |
|---|---|---|
| Two-stage bootloader | Stage 1 (512 bytes) loads stage 2, which reads the RAM map, enables A20, shows a logo and progress bar, and loads the kernel | `make run`, watch the splash |
| 32-bit protected mode | Stage 2 loads a GDT and sets `CR0.PE` | `regs` command |
| GDT + TSS | Separate kernel (Ring 0) and user (Ring 3) segments; the TSS gives the kernel stack for Ring 3 interrupts | Architecture doc, `gdt.asm` |
| 256-entry IDT | CPU exceptions, hardware IRQs and the `int 0x80` system call | `crash` command shows the panic screen |
| Panic screen | Kernel faults show registers and `CR2` instead of a silent freeze | `crash` |
| Stack canaries | `-fstack-protector-strong`: buffer overflows are caught and panic | `Makefile` flags |
| Boot splash with real stages | The progress bar moves as each real init step finishes | `make run` |

## 2. Memory

| Feature | What it means | Show it |
|---|---|---|
| Physical memory manager | A bitmap tracks every 4 KB page of RAM, sized from the BIOS map | `mem`, `pages` |
| Paging | Two-level page tables; each user program gets its own address space | `pages` |
| Guard pages | An unmapped page under every stack catches overflows at once | `start userfault` |
| Heap | `kmalloc`/`kfree`, first-fit | `mem`, `memtest` |
| Memory viewer | Hex dump of any kernel address | `hexdump 0x100000 64` |

## 3. Tasks and programs

| Feature | What it means | Show it |
|---|---|---|
| Preemptive multitasking | The 100 Hz timer switches between up to 8 tasks | `start counter`, `ps` |
| Priorities | `nice` gives a task more time slices | `nice <id> <1-4>` |
| Sleeping tasks | Tasks can sleep without using the CPU | `start countdown` |
| Ring 3 user mode | User code can not touch hardware or kernel memory | `start userdemo` |
| Fault isolation | A crashing user program is killed; the kernel keeps running | `start userfault` |
| System calls | `int 0x80`: write, sleep, exit, getpid, ticks, read_file, time | `start userdemo` |
| ELF32 loader | Loads real ELF programs into their own address space at `0x50000000` | `mkelf`, `exec` |
| Fair CPU accounting | Idle time is not charged to any task | `top` |
| Blocked tasks | A task waiting for an event is skipped by the scheduler until it is woken (no time limit, unlike sleeping) | `start producer`, wait 2 s, `ps` shows `blocked` |

### 3.1 Synchronization

| Feature | What it means | Show it |
|---|---|---|
| Counting semaphores | `sem_wait` takes a permit or blocks (no busy waiting); `sem_signal` hands the permit straight to the oldest waiter | `semtest` |
| No lost wake-up | Checking the value and blocking happen with interrupts off, so a signal can not slip in between | `semtest` |
| Producer-consumer | 5-slot bounded buffer guarded by `empty` (free slots), `full` (stored items) and `mutex` | `start producer`, `start consumer`, `sem` |
| Safe kill | Killing a task that holds the mutex or a permit gives it back (`on_kill`), so the other task never deadlocks | `kill 1`, `start producer`, `sem` shows `mutex 1` |
| Order check | Items must arrive 1, 2, 3...; any gap is counted as an order error | `sem` shows `Order errors: 0` |
| Live view | Buffer slots fill and empty in the accent color, with semaphore values, waiting tasks and Start/Stop buttons | Task Manager > Sync, or ask Alex "open the sync tab in task manager" |

![Task Manager Sync tab](../docs/images/sync_tab.png)

### 3.2 Scheduling simulator

A teaching tool: it computes and prints schedules; the real kernel scheduler stays round robin with priorities.

| Feature | What it means | Show it |
|---|---|---|
| FCFS, SJF | Non-preemptive: first come first served; shortest job first | `sched demo` |
| SRTF | Preemptive SJF: a newcomer with strictly less remaining time takes over | `sched demo` |
| Round Robin | Preemptive, quantum 2 by default (1-20); newcomers join the queue before the preempted process | `sched demo q=3` |
| Priority (both kinds) | Lower number = higher priority; the preemptive version lets a higher-priority arrival take over | `sched demo` |
| Gantt charts + times | Text Gantt chart with idle gaps, completion, turnaround, waiting, averages with 2 decimals (integer math) | `sched 0:8:3 2:2:1` |
| Summary + best | All six algorithms side by side and the best average waiting time | end of `sched demo` |

## 4. Drivers (virtual hardware in QEMU)

| Driver | Device | Used for |
|---|---|---|
| VGA text | `0xB8000` | The text shell and the panic screen |
| Framebuffer (Bochs VBE) | 1024x768, 32-bit color | The desktop, double buffered |
| Serial (COM1) | `0x3F8` | Log output and automated tests |
| Timer (PIT) | IRQ 0, 100 Hz | Scheduling, clocks, timeouts |
| Keyboard (PS/2) | IRQ 1 | Typing, shortcuts |
| Mouse (PS/2) | IRQ 12 | Pointer, clicks, drag |
| Disk (ATA PIO) | `0x1F0` | Saving files |
| Network (Intel e1000) | PCI | Internet + talking to Alex |
| Clock (CMOS RTC) | `0x70` | Date and time |
| PC speaker | Port `0x61` | Beeps and sounds |
| PCI bus | `0xCF8` | Finds the network card |

## 5. Files (TRFS v2, our own file system)

| Feature | Show it |
|---|---|
| Files saved on disk, kept after reboot | `write note.txt hello`, reboot, `cat note.txt` |
| Folders | `mkdir docs`, `cd docs`, `pwd` |
| Owners + permissions (read/write for owner and others) | `chmod`, sign in as guest |
| Private system files (`users.db`, `audit.log`) | as guest: `cat system/audit.log` says permission denied |
| File commands | `ls cat write append rm cp mv touch grep head tail wc find df` |
| Explorer ("This PC") with drives and tabs | open This PC on the desktop |

## 6. Security

| Feature | What it means | Show it |
|---|---|---|
| Salted PBKDF2-SHA-256 passwords | Passwords are never stored, only a slow salted hash | `sectest` |
| SHA-256, HMAC, random numbers | Our own crypto; SHA-256 core in Assembly, checked with official test vectors | `sectest` |
| Brute-force throttling | Repeated wrong passwords add a growing wait | wrong password 3 times |
| Lock screen + idle auto-lock | Start menu > Lock, or wait | Start menu |
| Audit log | Logins, denials, Alex actions are recorded (admin only) | Security Center > Events |
| Measured boot | Build writes SHA-256 hashes of boot code + kernel; TriOS checks them at boot | `integrity` |
| File integrity monitoring (FIM) | Detects changes to protected files | `fim` |
| Firewall | Simple stateless packet filter with an event log | `fw` |
| Security Center app | All of the above in one window | open Security Center |
| Permission-checked commands | `cat`, `grep`, `head`, `tail`, `wc` all check read permission | as guest |

## 7. Network

| Feature | Show it |
|---|---|
| DHCP (gets an IP address automatically) | `net` |
| DNS (names to IP addresses) | `ping example.com` |
| ICMP ping | `ping 10.0.2.2` |
| TCP + HTTP/1.x client | Browser with an `http://` address |
| HTTPS pages through the host gateway (checks every redirect, blocks private addresses) | Browser with an `https://` address while the bridge runs |

## 8. Desktop (Windows 11 style)

| Feature | Show it |
|---|---|
| Login and lock screens with clock | `make run` |
| Centered taskbar, Start menu, search, notification center, calendar | click around |
| Windows: move, resize, maximize, minimize, snap left/right | drag a title bar to the edge |
| 4 virtual desktops | keyboard shortcut or ask Alex "switch to desktop 2" |
| Clipboard with history and privacy rules | Ctrl+C / Ctrl+V |
| Drag and drop from This PC | drag a file |
| Rebindable shortcuts (Ctrl/Alt/Super) | Settings > Keyboard |
| Themes: dark mode, 4 wallpapers, accent colors | Settings > Display |
| Screenshots saved as BMP files | tray screenshot button |
| Fast drawing: idle redraw once a second, cursor-only repaint on mouse moves | Diagnostics shows low idle CPU |

**The 13 apps:** This PC (Explorer), Terminal, Browser, Settings (with Home dashboard), Task Manager (Processes + Sync tabs), Security Center,
App Manager, Text Editor, Calculator, Recovery, Image Viewer, Alex, System Diagnostics.

## 9. Shell (text command line and desktop Terminal)

| Group | Commands |
|---|---|
| System | `help clear echo about color history uptime dmesg clock reboot halt crash` |
| Live info | `top sysinfo win diag` |
| Files | `ls cat write append rm cp mv touch grep head tail wc find mkdir rmdir cd pwd chmod df` |
| Memory | `mem pages hexdump memtest` |
| Tasks | `ps start exec mkelf kill nice counter countdown producer consumer userdemo userfault` |
| Synchronization | `sem semtest` |
| Scheduling | `sched` |
| Network | `net ping` |
| Security | `sectest integrity fim fw` |
| Assembly | `calc cpuid regs strlen memcpy fpu apic sse sse3 bench disasm` |
| Desktop + AI | `desktop alex` |

Extras: command history (arrow keys), Tab completion, a colored prompt.

## 10. Assembly toolkit (the COAL part)

| Feature | What it shows | Show it |
|---|---|---|
| `rep movsd` / `rep stosd` copies and fills | String instructions move 4 bytes per step | `bench` |
| `asm_blend_row` | Integer alpha blending with packed multiply | `bench` (checks Assembly result equals C) |
| `asm_glyph_blit` | Draws letters by shifting bits into the carry flag | `bench` |
| `asm_sha256_compress` | Full SHA-256 round function in Assembly | `sectest` |
| `asm_add/sub/mul/div` | Arithmetic with overflow and divide-by-zero flags | `calc 7 / 0` |
| `asm_rdtsc` + `bench` | Counts CPU cycles to compare Assembly against C | `bench` |
| `asm_cpuid` | CPU vendor, brand, features, hypervisor | `cpuid` |
| `disasm` | Our own x86 disassembler reads the kernel's machine code | `disasm asm_fill32` |

## 11. Alex AI assistant

| Feature | Example | Safety |
|---|---|---|
| Voice (push-to-talk or "Hey Alex") and typed requests | "Hey Alex, open the calculator" | Keys only on the host |
| Open apps, run calculations | "what is 12 times 3 plus 4" | Allowlisted actions |
| Control windows and desktops | "close the calculator", "snap the terminal left", "switch to desktop 2" | Checked arguments |
| Open app tabs | "open the network tab in settings" | Only known tabs |
| Live system answers | "what's my CPU usage?", "what tasks are running?" | Read-only |
| Knows what is on screen (focused app, tab, windows) and the last 6 turns | "now close it" | Context only, no keys |
| Instant exact commands, no AI wait | "open the terminal" | Same checks |
| Screen vision | "what's on my screen?" | Refused before sign-in or while locked |
| Reminders | "remind me in 10 minutes to stretch" | 1-1440 minutes, 80 characters |
| Dictation into the Text Editor | "type hello world" | Printable text, 200 characters |
| Copy a result to the clipboard | "copy the calculator result" | Text never sent back to the AI |
| Spoken security alerts | after a wrong unlock password | Each alert spoken once |
| Terminal command | `alex open the browser` | Desktop session only |
| Shell commands | "list my files" | Changing commands need an Allow click; all audited; nothing while locked |
| Falls back when offline | Groq, then Gemini, then local rules | Still works with no key |

## 12. Testing

| What | How many | Command |
|---|---|---|
| Automated QEMU tests (types keys, clicks the mouse, checks screenshots) | 43 | `make test` |
| Alex bridge unit tests | 45 | `python tools/test_alex_bridge.py` |
| Continuous integration on GitHub | every pull request and push to `main` | automatic |

## 13. Honest limits (good to say in the viva)

- Runs in QEMU only, not on real hardware (no USB, AHCI or ACPI drivers).
- No TLS inside TriOS: HTTPS pages go through the host gateway.
- TRFS holds up to 64 files of 64 KB each; US keyboard layout only.
- Kernel must stay under 458,752 bytes (currently about 355 KB).
