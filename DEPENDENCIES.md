# TriOS — Complete Dependencies & Copy-Paste Setup Commands (`DEPENDENCIES.md`)

Share this guide with any teammate setting up **TriOS** on a fresh laptop/PC so they can install every required tool, verify versions, build `trios.img`, boot the GUI Desktop, and pass all **34/34** automated QEMU tests cleanly.

---

## Option A — Windows 10 / 11 (Recommended: PowerShell + MSYS2 UCRT64)

### 1. Install Git & MSYS2 (Run in PowerShell)
*(Skip if Git and MSYS2 are already installed at `C:\msys64`.)*
```powershell
winget install Git.Git
winget install MSYS2.MSYS2
```
> Keep MSYS2's default install folder **`C:\msys64`**.

---

### 2. Clone TriOS & Sync Latest `main`
```powershell
git clone https://github.com/M-Farhan11/tri-os.git
cd tri-os
git switch main
git pull origin main
```

---

### 3. Install All Required Toolchain Packages (Run Once in PowerShell)
This initializes MSYS2 package databases (safe on existing installs too) and installs `nasm`, `clang`, `lld`, `llvm-tools`, `qemu`, `python`, and `make`:

```powershell
& "C:\msys64\usr\bin\bash.exe" -lc "pacman -Sy --noconfirm --needed mingw-w64-ucrt-x86_64-nasm mingw-w64-ucrt-x86_64-clang mingw-w64-ucrt-x86_64-lld mingw-w64-ucrt-x86_64-llvm-tools mingw-w64-ucrt-x86_64-qemu mingw-w64-ucrt-x86_64-python make"
```

*(Alternatively, run the repository script directly:)*
```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
```

> **If your teammate receives an MSYS2 keyring error on a fresh PC**, initialize keys first:
> ```powershell
> & "C:\msys64\usr\bin\bash.exe" -lc "pacman-key --init && pacman-key --populate msys2"
> ```

---

### 4. Verify Every Installed Tool
```powershell
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; nasm -v; clang++ --version; ld.lld --version; llvm-objcopy --version; qemu-system-i386 --version; make --version; python3 --version'
```

*(What each package is for — do **NOT** run `pip install -r requirements.txt`, because `requirements.txt` lists OS tools, not Python libraries:)*
- `mingw-w64-ucrt-x86_64-nasm` — 16-bit & 32-bit x86 assembler (`boot/`, `asmlib/`, `kernel/arch/`)
- `mingw-w64-ucrt-x86_64-clang` — freestanding `clang++ --target=i686-elf` compiler (never use Windows `g++`)
- `mingw-w64-ucrt-x86_64-lld` — `ld.lld -m elf_i386` bare-metal ELF linker
- `mingw-w64-ucrt-x86_64-llvm-tools` — `llvm-objcopy` converting ELF to flat `kernel.bin`
- `mingw-w64-ucrt-x86_64-qemu` — `qemu-system-i386` (Bochs VBE `1024×768×32`, PS/2 mouse/kbd, ATA PIO, `e1000` SLIRP NIC)
- `mingw-w64-ucrt-x86_64-python` — Python 3 standard library only for `tests/run_tests.py`
- `make` (+ MSYS2 coreutils `cat`, `wc`, `tail`, `od`, `tr`, `truncate`)

---

### 5. Build, Test & Launch TriOS (From Windows PowerShell)
Always run inside the `tri-os` folder:

```powershell
# Clean build (produces build/trios.img)
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make clean && make'

# Run all 34 automated QEMU tests (headless)
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make test'

# Boot TriOS Desktop OS in QEMU window
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'
```

*(If using the **MSYS2 UCRT64** terminal directly instead of PowerShell:)*
```bash
cd "/d/path/to/tri-os"   # quote path if it has spaces
make clean && make
make test
make run
```

**Default Login Credentials inside TriOS:**
- **Admin:** `admin` / `trios`
- **Standard User:** `guest` / `guest`

---

## Option B — Ubuntu / Debian / WSL Linux

```bash
sudo apt update
sudo apt install -y git nasm clang lld llvm qemu-system-x86 make python3

git clone https://github.com/M-Farhan11/tri-os.git
cd tri-os
make clean && make
make test
make run
```

---

## Option C — Optional Packages Only for Upcoming "Alex" Voice Assistant ([ai_assistant.md](ai_assistant.md))

Not required to build or run the current OS. When implementing the host voice bridge (`tools/alex_bridge.py`), install inside a Python venv on the host:

```powershell
python -m venv .venv-alex
.\.venv-alex\Scripts\Activate.ps1
pip install requests sounddevice numpy pyttsx3
```

And export your LLM API keys in the host terminal session (never commit keys to Git or inside `kernel/`):
```powershell
$env:GEMINI_API_KEY = "YOUR_GEMINI_KEY"
$env:GROQ_API_KEY   = "YOUR_GROQ_KEY"
```

---

## Next Reading for Your Teammate Before Coding
1. [CLAUDE.md](CLAUDE.md) — Rules & mandatory design system enforcement
2. [design.md](design.md) — Exact colors, typography, icons, window/taskbar layout
3. [context.md](context.md) & [architecture.md](architecture.md) — Kernel invariants & APIs
4. [HANDOFF.md](HANDOFF.md) — Current status & next tasks
5. [ai_assistant.md](ai_assistant.md) — Full step-by-step plan for **Alex** (Gemini primary + Groq fallback)
