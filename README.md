# TriOS

A small 32-bit x86 kernel with a command-line interface, built as a semester
project for **Computer Organization and Assembly Language (COAL)**.

Assembly sits at the bottom (bootloader, interrupt stubs, port I/O, math and
string routines) and freestanding C++ sits on top (drivers, heap, file system,
multitasking, shell). There is no GUI, no GRUB and no standard library.

![TriOS boot screen](docs/images/boot.png)
![TriOS shell](docs/images/shell.png)
![Background tasks](docs/images/tasks.png)

## Commands

| Group | Command | What it does |
|---|---|---|
| System | `help [command]` | List commands or explain one |
| | `clear`, `echo <text>`, `about` | Clear the screen, print text, show the version |
| | `color [text] [background]` | List or set screen colors |
| | `history`, `uptime` | Recent commands (also up/down keys), time since boot |
| | `reboot`, `halt` | Restart, power off |
| | `crash` | Divide by zero on purpose to show the panic screen |
| Assembly | `calc <a> <+ - * / %> <b>` | Signed 32-bit math with overflow detection |
| | `cpuid`, `regs` | Identify the CPU, show registers and flags |
| | `strlen <text>` | Count characters with `REPNE SCASB` |
| Memory | `mem` | Heap usage and the BIOS memory map |
| | `hexdump <address> [count]` | Raw memory; try `hexdump 0x7c00` to see the boot sector |
| | `memtest` | Test the heap allocator |
| Files | `ls`, `cat <file>`, `rm <file>` | List, print, delete |
| | `write <file> <text>`, `append <file> <text>` | Create or replace, add a line |
| Tasks | `ps`, `kill <id>` | List tasks and their CPU use, stop one |
| | `start <clock\|counter\|countdown>` | Run a demo program in the background |

Files live in memory and disappear on reboot.

## Setup

New here? Follow the [usage guide](docs/usage.md). The programs you need are listed in
[requirements.txt](requirements.txt).

**Windows:** install [MSYS2](https://www.msys2.org), then run
`powershell -ExecutionPolicy Bypass -File scripts/setup.ps1`, or run this in the
"MSYS2 UCRT64" terminal:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{nasm,clang,lld,llvm-tools,qemu,python} make
```

**Ubuntu / WSL:**

```bash
sudo apt install nasm clang lld llvm qemu-system-x86 make python3
```

## Build and run

On Windows, use the "MSYS2 UCRT64" terminal and quote the folder path in `cd` if it has spaces.

| Command | Effect |
|---|---|
| `make` | Build `build/trios.img` |
| `make run` | Boot it in a QEMU window |
| `make test` | Boot it headless and run the automated tests |
| `make debug` | Boot paused, waiting for GDB on port 1234 |
| `make clean` | Delete build output |

## Documentation

- [Usage](docs/usage.md): install, start, test and change the project
- [Vision](docs/vision.md): why this project exists and what is out of scope
- [Architecture](docs/architecture.md): layers, boot sequence, memory map
- [Design](docs/design.md): the choices made and the reasons
- [Roadmap](docs/roadmap.md): milestones
- [Current state](docs/current-state.md): what works and known limits
- [Team](docs/team.md): members and areas to extend
