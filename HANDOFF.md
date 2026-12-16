# TriOS Developer Handoff (`HANDOFF.md`)

## 1. Current Project Status
- **Phase Completed:** Virtual Desktop OS semester-project suite complete (Bootloader, Paging/Guard Pages, `-fstack-protector-strong` stack canaries, SHA-256/RDTSC CSPRNG, `INT 0x80` syscalls incl. `SYS_READ_FILE`/`SYS_TIME`, `TRFS v2` folders/ACLs, PBKDF2 Auth & Audit Log, Intel `e1000` IPv4/TCP/DNS/HTTP networking, Windows/Ubuntu-style Desktop GUI, 11 Native Apps incl. Image Viewer & BMP Screenshot Utility, enhanced My PC/Terminal/Browser/Settings/Task Manager, Viva Prep Guide).
- **Build & Test Status:** Clean build (`clang++ -Wall -Wextra -fstack-protector-strong`, `0` warnings/errors, `build/kernel.bin` = `168,500` / `458,752` bytes), **34/34 automated QEMU tests passing** (`make test`).

## 2. Current Branch & Commit
- **Branch:** `main` (pushed on `origin/main` — updated cleanly in commit following `326b8f4`).

## 3. What Was Implemented in the Latest Session
1. **Kernel & Crypto Hardening (`Makefile`, `panic.cpp`, `sha256.cpp`, `auth.cpp`, `syscall.cpp`, `commands_tasks.cpp`):**
   - Enabled `-fstack-protector-strong` (`__stack_chk_guard = 0x005A4E3Cu`, `__stack_chk_fail()`), keeping `gnu::no_stack_protector` on Ring-3 `.user_text` demo stubs so Ring-3 code never accesses Ring-0 `.data`.
   - Added SHA-256 + `RDTSC`-jitter CSPRNG (`csprng_seed()`, `csprng_bytes()`) replacing LCG salt generation.
   - Added `SYS_READ_FILE` (pointer & ACL-checked file read) and `SYS_TIME` syscalls.
2. **UI & App Upgrades (`gfx.cpp`, `ui.h`, `apps_user.cpp`, `apps_sys.cpp`, `desktop.cpp`):**
   - Added hover state tracking in `ui_btn`, shared `ui_scrollbar`, corner window resizing (`320x220` min), refined `User` & `Bell` pixel icons, `Image Viewer` (`.bmp` parser + seeded `pics/trios.bmp`), and `Screenshot Utility` (`shots/shot_N.bmp` live capture from Taskbar/Context Menu/Viewer).
   - Enhanced **My PC** (Quick-Access sidebar, scrolling, `.bmp`/`.elf` launch), **Terminal** (quick chips, colored `user@trios:/cwd$` prompt, Tab completion, scroll), **Browser** (`about:home` start page, scroll, `[LOCAL]`/`[HTTP]`/`[HTTPS N/A]` status badge), **Settings** (4 wallpapers incl. `Ubuntu` preset, 4 accent colors), **Task Manager** (`%CPU` + `Run ELF Demo`), and **Login Screen** (top-center RTC clock/date + `e1000` status).
   - Fixed first-frame blit ordering (`render_all(); fb_present();` before `"desktop: fb ready"`), Terminal `sectest` chip width, and Start button padding.
3. **QMP Verification & Documentation (`tests/run_tests.py`, `docs/viva.md`, docs sync):**
   - Added `VM.move_and_click()` + `test_desktop_apps_and_recovery_security` (QMP click test covering pre-login Recovery read-only enforcement, Screenshot -> Image Viewer, and Start -> Lock -> Unlock).
   - Created `docs/viva.md` for semester-project viva preparation.

## 4. Build, Run & Test Commands
From PowerShell inside `D:\CUIWAH\5th sem\COL\semester project\tri-os`:
```powershell
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make test'
```
Or inside MSYS2 UCRT64 / Ubuntu / WSL: `make`, `make run`, `make test`, `make debug`, `make clean`.

## 5. Tests Executed & Actual Results
- **Command:** `make clean && make && wc -c build/kernel.bin && make test`
- **Result:** **34/34 passed** (`exit code 0`), `build/kernel.bin` = `168,500` bytes.
- Visual PNG verification of Login Screen, Desktop + My PC + Terminal, and Image Viewer completed cleanly.

## 6. Known Limitations
- **TLS / HTTPS (`SEC-14`):** Plaintext `http://` works; HTTPS/TLS requires a future mbedTLS + X.509 integration.
- **Virtual Scope:** Verified on QEMU (`qemu-system-i386`) virtual hardware only per semester-project scope.
