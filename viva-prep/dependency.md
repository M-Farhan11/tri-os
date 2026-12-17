# TriOS Dependencies (viva guide)

**Short answer for the viva:** TriOS itself uses **no outside libraries at all**.
The Assembly and C++ code inside the OS is 100% our own. There is no C library, no C++ standard library,
and no graphics or network library. We wrote `memcpy`, `printf` (`kprintf`), the heap, the font, the TCP/IP
stack and SHA-256 ourselves.

Outside libraries are only used by the **tools that run on the host PC**: the compilers, the emulator, and
the Python bridge and tests. Almost all the Python is the standard library that comes with Python.

```mermaid
flowchart TB
    subgraph BUILD["Build tools (host)"]
        NASM["nasm: assembles .asm"]
        CLANG["clang++: compiles C++ for i686-elf"]
        LLD["ld.lld: links the kernel"]
        OBJ["llvm-objcopy: makes a flat binary"]
        MAKE["make: runs the build"]
    end
    subgraph OS["TriOS (inside QEMU)"]
        ASM["Assembly: our own code"]
        CPP["C++: our own code"]
    end
    subgraph RUN["Run + test tools (host)"]
        QEMU["qemu-system-i386: the virtual PC"]
        PY["Python 3 standard library"]
        OPT["optional: sounddevice + numpy (microphone)"]
        CLOUD["cloud APIs: Groq, Gemini (over HTTPS)"]
    end
    NASM --> ASM
    CLANG --> CPP
    ASM --> LLD
    CPP --> LLD
    LLD --> OBJ --> QEMU
    PY --> QEMU
    PY --> CLOUD
    OPT --> PY
```

---

## 1. Assembly (NASM)

**Libraries used: none.** NASM is only the program that turns our `.asm` text into machine code.

| What | Purpose |
|---|---|
| `nasm` (assembler) | Turns `.asm` files into machine code. Flat binary for the bootloader (`-f bin`), ELF objects for the kernel (`-f elf32`) |
| BIOS services (`int 0x10`, `int 0x13`, `int 0x15`) | Used **only in the bootloader**, before the kernel runs: print text, read disk sectors, get the RAM map (E820). These are built into the PC firmware, not a library |

Our own Assembly routines (in `asmlib/` and `kernel/arch/`):

| File | Routines | What they do, in easy words |
|---|---|---|
| `asmlib/memory.asm` | `memcpy`, `memmove`, `memset`, `memcmp`, `fast_blit_rgba32` | Copy, move, fill and compare memory fast with `rep movsd` / `rep stosd` |
| `asmlib/string.asm` | `strlen`, `strcmp`, `strcpy` | Basic text functions |
| `asmlib/math.asm` | `asm_add`, `asm_sub`, `asm_mul`, `asm_div` | Calculator maths with overflow and divide-by-zero checks (the `calc` command) |
| `asmlib/cpu.asm` | `asm_cpuid`, `asm_registers`, `asm_rdtsc` | Ask the CPU who it is, show registers, read the cycle counter for `bench` |
| `asmlib/pixel.asm` | `asm_fill32`, `asm_blend_row`, `asm_glyph_blit` | Fill rectangles, mix see-through colors, draw text letters on the screen |
| `asmlib/sha256.asm` | `asm_sha256_compress` | The core step of the SHA-256 hash (used for passwords and the integrity check) |
| `kernel/arch/entry.asm` | `_start` | First kernel instruction: set up the stack and call `kernel_main` |
| `kernel/arch/gdt.asm` | `gdt_init`, `tss_set_stack` | Memory segments and the task state segment (for Ring 3 to Ring 0 switches) |
| `kernel/arch/interrupts.asm` | `interrupt_stubs`, `idt_load` | Entry points for all 256 interrupts; save registers, call C++, `iret` |
| `kernel/arch/paging.asm` | `vmm_enable_paging`, `vmm_switch_directory`, `vmm_invlpg` | Turn on paging (`CR0`), change address space (`CR3`), flush one page from the TLB cache |
| `kernel/arch/switch.asm` | `task_switch`, `user_trampoline` | Swap stacks between tasks; jump into Ring 3 for user programs |
| `kernel/arch/ports.asm` | `inb`, `outb`, `inw`, `outw` | Read and write device I/O ports |
| `kernel/arch/cpu.asm` | `cpu_lock`, `cpu_unlock`, `cpu_wait`, `cpu_halt` | Turn interrupts off/on (`cli`/`sti`), sleep until the next interrupt (`hlt`) |

---

## 2. C++ (freestanding C++17)

**Libraries used: none.** These compiler flags (in the `Makefile`) make sure of it:

| Flag | Meaning in easy words |
|---|---|
| `--target=i686-elf` | Build for a bare 32-bit x86 machine, not for Windows or Linux |
| `-ffreestanding` | "There is no operating system under me": no standard library is assumed |
| `-fno-exceptions -fno-rtti` | Turn off `throw`/`catch` and runtime type info, which need library support |
| `-mgeneral-regs-only` | No floating point or SSE: the kernel does not save those registers on task switch |
| `-fstack-protector-strong` | Adds a "canary" value on the stack; if a buffer overflow changes it, the kernel panics instead of running bad code |

| Tool | Purpose |
|---|---|
| `clang++` | Compiles C++ to 32-bit machine code (MSYS2's `g++` can not be used: it makes Windows programs) |
| `ld.lld` + `kernel/linker.ld` | Joins all objects into one kernel and places it at address 1 MB |
| `llvm-objcopy` | Strips the ELF wrapper to get the raw bytes the bootloader loads |

What we wrote ourselves instead of using a library:

| Normally from a library | Our version | File |
|---|---|---|
| `printf` | `kprintf` | `kernel/lib/console.cpp` |
| `malloc` / `free` / `new` | `kmalloc` / `kfree` (first-fit heap) | `kernel/mm/heap.cpp` |
| `string.h` | `memcpy`, `strlen`, ... in Assembly; `shell_copy`, `parse_u32` | `asmlib/`, `kernel/lib/parse.cpp` |
| Crypto library (OpenSSL) | SHA-256, HMAC, PBKDF2, random numbers | `kernel/security/sha256.cpp`, `asmlib/sha256.asm` |
| Network library | Ethernet, ARP, IPv4, ICMP, DHCP, UDP, DNS, TCP, HTTP | `kernel/net/net.cpp` |
| GUI toolkit | Windows, buttons, tabs, fonts, icons | `kernel/gui/gfx.cpp`, `font.cpp`, `ui.h` |
| File system | TRFS v2 | `kernel/fs/ramfs.cpp` |
| Disassembler library | `disasm` | `kernel/shell/disasm.cpp` |

---

## 3. Python (host tools)

Python runs only on the host PC, never inside TriOS.

### 3.1 Python files and what they use

| File | Job |
|---|---|
| `tools/alex_bridge.py` | The Alex AI bridge: speech, AI planning, screen vision, reminders, web gateway for the Browser |
| `tools/test_alex_bridge.py` | 45 unit tests for the bridge (no network or keys needed) |
| `tests/run_tests.py` | Starts QEMU and runs the 37 automated OS tests |
| `tools/manifest.py` | At build time, writes SHA-256 hashes of the boot code and kernel onto the disk |

### 3.2 Standard library modules (come with Python, nothing to install)

| Module | Used in | Purpose, in easy words |
|---|---|---|
| `http.server` | bridge, tests | Runs the small web server TriOS talks to (the tests use a fake one) |
| `http.client` | bridge | Keeps HTTPS connections to Groq/Gemini open, so each AI call takes 0.3 s instead of 2-6 s |
| `urllib.request`, `urllib.parse`, `urllib.error` | bridge, tests | Build and send web requests, read query strings like `?user=admin` |
| `json` | bridge, tests | Read and write the AI's JSON answers and QMP messages |
| `socket` | bridge, tests | Talk to QEMU's control port (QMP) and the serial port; check web hosts |
| `ipaddress` | bridge | Block the Browser gateway from reaching private addresses (your own PC or network) |
| `threading` | bridge, tests | Run the web server, voice and reminder timers at the same time |
| `subprocess` | bridge, tests | Start QEMU; run the text-to-speech engine (PowerShell / `say` / `espeak`) |
| `re` | bridge, tests | Match commands like "remind me in 5 minutes to ..." and check test output |
| `base64` | bridge | Send audio and screenshots to the AI as text |
| `zlib`, `struct` | bridge | Build a PNG image from the QEMU screenshot (screen vision) |
| `wave`, `io` | bridge | Package microphone audio as a WAV file for speech-to-text |
| `html` | bridge | Turn web page HTML into readable text for the TriOS Browser |
| `tempfile`, `os` | bridge, tests | Temporary files (screenshots, disk copies); read the `.env` keys file |
| `uuid` | bridge | Unique boundary for file uploads to the speech API |
| `winsound` | bridge (Windows) | A short beep when the microphone starts listening |
| `argparse`, `sys`, `time`, `shutil` | all | Command-line options, timing, copying files |
| `hashlib` | manifest | SHA-256 hashes of the boot code and kernel |
| `unittest` | bridge tests | The test framework for the 45 bridge tests |

### 3.3 Optional packages (install with pip)

```text
python -m pip install sounddevice numpy
```

| Package | Purpose |
|---|---|
| `sounddevice` | Records from the microphone (voice input). Without it you can still type to Alex |
| `numpy` | Holds the recorded sound samples and measures loudness, so recording stops when you stop talking |

### 3.4 Online services (not libraries, reached over HTTPS)

| Service | Purpose |
|---|---|
| Groq (`qwen3.8-27b` model, Whisper) | First choice: plans Alex's actions, phrases answers, turns speech into text |
| Gemini (`gemini-3.5-flash-lite`) | Backup when Groq fails; also used for screen vision |
| Local rules | Used when neither key works: Alex still opens apps and answers exact commands |

Keys live only in the host's `.env` file (ignored by git).

---

## 4. Programs you install

| Program | Why |
|---|---|
| Git | Get the code |
| MSYS2 (UCRT64) on Windows | Gives `make`, `nasm`, `clang`, `lld`, `llvm-objcopy`, `qemu`, `python3` |
| QEMU (`qemu-system-i386`) | The virtual 32-bit PC that runs TriOS |

Setup: `scripts/setup.ps1` (Windows) or `sudo apt install git nasm clang lld llvm qemu-system-x86 make python3` (Ubuntu/WSL).
Run commands: [../run.txt](../run.txt).
