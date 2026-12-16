# TriOS

A small 32-bit x86 kernel with a command-line interface, built as a semester
project for **Computer Organization and Assembly Language (COAL)**.

Assembly sits at the bottom (bootloader, interrupt stubs, port I/O, math and
string routines) and freestanding C++ sits on top (drivers, heap, file system,
shell). There is no GUI, no GRUB and no standard library.

> **Status:** see [docs/current-state.md](docs/current-state.md) for what works today.

## Setup

**Windows:** install [MSYS2](https://www.msys2.org), then run this in the
"MSYS2 UCRT64" terminal:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{nasm,clang,lld,llvm-tools,qemu,python} make
```

**Ubuntu / WSL:**

```bash
sudo apt install nasm clang lld llvm qemu-system-x86 make python3
```

## Build and run

| Command | Effect |
|---|---|
| `make` | Build `build/trios.img` |
| `make run` | Boot it in a QEMU window |
| `make test` | Boot it headless and run the automated tests |
| `make debug` | Boot paused, waiting for GDB on port 1234 |
| `make clean` | Delete build output |

## Documentation

- [Vision](docs/vision.md): why this project exists and what is out of scope
- [Architecture](docs/architecture.md): layers, boot sequence, memory map
- [Design](docs/design.md): the choices made and the reasons
- [Roadmap](docs/roadmap.md): milestones
- [Current state](docs/current-state.md): what works and known limits
- [Team](docs/team.md): members and areas to extend
