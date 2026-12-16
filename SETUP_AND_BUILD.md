# TriOS Setup and Build Guide

See [docs/usage.md](docs/usage.md) for the team's onboarding walkthrough. This file documents the verified local Windows MSYS2 UCRT64 setup used on this machine.

## 1. Verified Local Toolchain
Installed in `C:\msys64`:
- `nasm` `3.02` (`/ucrt64/bin/nasm`)
- `clang++` `23.1.7` (`/ucrt64/bin/clang++`)
- `ld.lld` `23.1.7` (`/ucrt64/bin/ld.lld`)
- `llvm-objcopy` (`/ucrt64/bin/llvm-objcopy`)
- `qemu-system-i386` `11.1.4` (`/ucrt64/bin/qemu-system-i386`)
- `make` `4.4.1` (`/usr/bin/make`)
- `python3` `3.14.11` (`/ucrt64/bin/python3`)

## 2. Build & Run Commands
Open **MSYS2 UCRT64** (or invoke `C:\msys64\usr\bin\bash.exe -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; ...'`):

```bash
cd "/d/CUIWAH/5th sem/COL/semester project/tri-os"
make clean && make   # Builds build/trios.img (2 MB)
make test            # Boots headless QEMU and runs all 22 automated tests
make run             # Opens interactive QEMU window
make debug           # Starts QEMU paused for GDB on port 1234
```

## 3. Notes for Windows PowerShell Users
- Do **not** run `make` directly in plain Windows PowerShell; [Makefile](file:///d:/CUIWAH/5th%20sem/COL/semester%20project/tri-os/Makefile) uses POSIX utilities (`wc`, `tail`, `od`, `tr`, `cat`, `truncate`) provided by MSYS2.
- Do **not** compile kernel C++ files with MSYS2 `g++`; the Makefile targets bare-metal 32-bit ELF via `clang++ --target=i686-elf`.
