# TriOS Developer Handoff (`HANDOFF.md`)

## 1. Current Project Status
- **Phase Completed:** Phases 1–10 complete (Desktop GUI OS with 10 native apps, HAL drivers, `TRFS v2` with folders/ACLs, PBKDF2 auth/audit, `e1000` IPv4/TCP/DNS/HTTP networking). Phases 11–13 partially complete (HTTP works; TLS/HTTPS, hardware CSPRNG, stack canaries, Image Viewer/Screenshot Utility, and per-app click tests remain pending).
- **Build & Test Status:** Clean build (`clang++ -Wall -Wextra`, `0` warnings/errors, `build/kernel.bin` = `143,048` / `458,752` bytes), **33/33 automated QEMU tests passing** (`make test`).

## 2. Current Branch & Commit
- **Branch:** `main` (tracking `origin/main` at `e1af49f` — `Merge pull request #12 from M-Farhan11/feat/multitasking`).
- **Working Tree:** **Uncommitted local changes only** (per user instruction: **nothing committed or pushed to GitHub**).

## 3. What Was Implemented in the Latest Session
1. **Desktop GUI Boot Integration (`kernel/kernel.cpp`, `kernel/gui/desktop.cpp`, `kernel/shell/commands_system.cpp`):**
   - Added QEMU `fw_cfg` (`0x510`/`0x511`) probe for `opt/trios=cli` so `make run` boots straight into the `1024x768x32` graphical Login Screen (`desktop_run()`), while automated CLI tests run headless serial CLI and can still launch GUI via `desktop`.
   - Fixed **Critical `SEC-11` auth bypass**: Login Screen `Recovery` button now opens an isolated unauthenticated `recovery_standalone` diagnostics window (no silent `auth_login("admin", ...)`), and `Drop to CLI` / `Reset User FS` require `auth_is_logged_in() && auth_is_admin()`.
2. **Authentication & ACL Hardening (`kernel/security/auth.cpp`, `kernel/shell/commands_system.cpp`):**
   - Fixed **`SEC-12`**: `save_users()` and `audit_log()` now use `FS_MODE_PRIVATE` (`0x60`) instead of octal `060`/`064`, `audit_read_all()` denies reads to non-admin logged-in users, and `auth_login()` returns `LoginResult::Throttled` on the 3rd failed attempt.
   - Added `sectest` command & `test_security_primitives` (verifies FIPS `SHA-256("abc")`, PBKDF2 login/lock/unlock, `guest` ACL denial on `system/audit.log` & `system/users.db`, and brute-force throttling).
3. **Desktop UI Polish & Regression Fixes (`kernel/gui/desktop.cpp`, `kernel/gui/apps_user.cpp`, `tests/run_tests.py`):**
   - Added two-line word wrapping for long desktop icon labels (`Task Manager`, `Security Center`, `App Manager`, `Text Editor`) — verified visually via `1024x768` QMP `screendump` PNGs.
   - Fixed `calc_parse_i32()` & subtraction operator precedence in GUI `Calculator`.
   - Added `test_security_primitives` and `test_desktop_gui_boot_and_login` in `tests/run_tests.py` and updated `test_asm_commands` `eip=001` range check.

## 4. Files Created or Modified
- **Created earlier in project upgrade:** `kernel/include/{ata.h,audio.h,auth.h,desktop.h,e1000.h,elf.h,fb.h,gfx.h,klog.h,mouse.h,net.h,pci.h,pmm.h,rtc.h,sha256.h,syscall.h,vmm.h}`, `kernel/arch/{paging.asm,syscall.cpp}`, `kernel/drivers/{ata.cpp,audio.cpp,e1000.cpp,fb.cpp,mouse.cpp,pci.cpp,rtc.cpp}`, `kernel/gui/{apps_sys.cpp,apps_user.cpp,desktop.cpp,font.cpp,gfx.cpp,ui.h}`, `kernel/lib/klog.cpp`, `kernel/mm/{pmm.cpp,vmm.cpp}`, `kernel/net/net.cpp`, `kernel/security/{auth.cpp,sha256.cpp}`, `kernel/task/elf.cpp`, plus root docs (`plan.md`, `HANDOFF.md`, `PROJECT_ASSESSMENT.md`, `TECHNICAL_ARCHITECTURE.md`, `BOOTLOADER_PLAN.md`, `IMPLEMENTATION_PLAN.md`, `SECURITY_AUDIT.md`, `SETUP_AND_BUILD.md`, `TESTING_REPORT.md`).
- **Modified in latest pass:** `kernel/kernel.cpp`, `kernel/gui/{apps_sys.cpp,apps_user.cpp,desktop.cpp}`, `kernel/security/auth.cpp`, `kernel/shell/commands_system.cpp`, `tests/run_tests.py`, `docs/current-state.md`, `plan.md`, `HANDOFF.md`, `TECHNICAL_ARCHITECTURE.md`, `SECURITY_AUDIT.md`, `TESTING_REPORT.md`.

## 5. Build and Run Commands
From PowerShell in `D:\CUIWAH\5th sem\COL\semester project\tri-os`:
```powershell
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make clean && make'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make test'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'
```
Or inside MSYS2 UCRT64: `cd "/d/CUIWAH/5th sem/COL/semester project/tri-os"` -> `make`, `make test`, `make run`.

## 6. Tests Executed & Actual Results
- **Command:** `make clean && make && wc -c build/kernel.bin && make test`
- **Result:** **33/33 passed** (`exit code 0`), `build/kernel.bin` = `143,048` bytes.
- Includes `test_network_stack` (`e1000` DHCP + `ping 10.0.2.2`), `test_security_primitives`, `test_desktop_gui_boot_and_login` (Login Screen `1024x768` QMP screendump + `trios\n` login -> Desktop), and visual inspection of Login Screen & Desktop PNG screenshots.

## 7. Known Bugs & 8. Unresolved Issues
- **No TLS / HTTPS (`SEC-14`):** Browser supports plaintext `http://` only; sites enforcing HTTPS (`google.com`, `bing.com`) cannot complete TLS handshakes until CSPRNG + mbedTLS/BearSSL are added.
- **Unchecked Per-App Interactive Flows:** Individual mouse-click tests for `My PC`, `Settings`, `Browser`, and `Recovery` pre-login UI are not yet scripted in `tests/run_tests.py`.
- **Window Edge Resize & Missing Utilities:** Windows drag/minimize/maximize/close cleanly without edge-drag resizing; standalone `Image Viewer` and `Screenshot Utility` are not built yet.

## 9. Dependencies & Setup Requirements
- Windows host with MSYS2 at `C:\msys64` (`UCRT64`: `nasm`, `clang`, `lld`, `llvm-tools`, `qemu`, `python`, `make`).

## 10. Next Recommended Tasks
1. Add QMP mouse-click tests in `tests/run_tests.py` covering Start Menu, `Recovery` read-only enforcement, `My PC`, and `Browser` HTTP.
2. Implement `RDRAND`/jitter CSPRNG + reviewed TLS library (mbedTLS) for HTTPS in Browser.
3. Add standalone `Image Viewer`, `Screenshot Utility`, window edge resizing, and `-fstack-protector-strong`.

## 11. Important Architectural Decisions
- **Boot Mode Split:** Default boot (`make run`) enters `desktop_run()`; headless CLI tests pass QEMU `-fw_cfg name=opt/trios,string=cli` so all CLI & GUI regression tests share one binary.
- **ACL Permission Byte Format:** `TRFS v2` `mode` nibbles are hex (`0x64` = `FS_MODE_DEFAULT`, `0x60` = `FS_MODE_PRIVATE`), NOT C octal (`060` = `0x30`!). Always use `FS_MODE_*` constants.

## 12. Security Considerations
- **Fixed in this session:** Pre-login Recovery auth bypass (`SEC-11`), `system/users.db` & `system/audit.log` `FS_MODE_PRIVATE` octal bug & `audit_read_all()` bypass (`SEC-12`).
- **Remaining open risks:** Demo seeded passwords (`admin`/`trios`, `guest`/`guest`), LCG+tick salt PRNG (`SEC-13`), plaintext HTTP without TLS (`SEC-14`), and absent compiler stack canaries (`SEC-15`).
