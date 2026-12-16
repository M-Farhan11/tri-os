# TriOS Testing Report

## 1. Environment & Build Verification
- **Command:** `make clean && make && wc -c build/kernel.bin && make test` (in MSYS2 UCRT64 `bash.exe` with `PATH=/ucrt64/bin:/usr/bin:$PATH`)
- **Build Result:** Passed with `0` compiler warnings (`-Wall -Wextra -fstack-protector-strong`) and `0` linker errors.
- **Artifacts Verified:**
  - `build/stage1.bin`: `512` bytes, boot signature `0xAA55` (`55aa`)
  - `build/stage2.bin`: `4,096` bytes
  - `build/kernel.bin`: `168,500` bytes (limit `458,752` bytes)
  - `build/trios.img`: `2,097,152` bytes (`2` MB raw image)

## 2. Automated QEMU Test Suite (`make test`)
Executed `python3 tests/run_tests.py --qemu qemu-system-i386 --image build/trios.img` in headless QEMU (`-display none -no-reboot -m 64`) with QMP keyboard/mouse injection and framebuffer screendump inspection:

| Test | Scope | Result |
|---|---|---|
| `test_boot` .. `test_halt` (11 tests) | Stage 2 banner, E820, keyboard/line editing, NMI panic, CLI commands, history, 127-char limit, crash, reboot, halt | PASS |
| `test_calc`, `test_asm_commands` (2 tests) | Checked 32-bit asm math, `cpuid`, `regs` (`eip=001...`), `strlen` | PASS |
| `test_memory_commands`, `test_paging_guard_page`, `test_hexdump` (3 tests) | Heap, PMM, `CR3`, stack guard page `#PF`, mapped memory checks | PASS |
| `test_files` .. `test_disk_persistence` (5 tests) | `TRFS v2` 64 slots, `mkdir`/`cd`/`pwd`/`rmdir`, utilities (`cp`/`mv`/`touch`/`grep`/`df`), ATA persistence across reboot | PASS |
| `test_preemption` .. `test_many_tasks` (5 tests) | 100 Hz preemption, sleep, task completion, error handling, 8-task cap | PASS |
| `test_ring3_syscalls`, `test_ring3_fault_isolation`, `test_dmesg_and_tab_completion`, `test_elf32_exec` (4 tests) | Ring-3 `INT 0x80` syscalls, `#PF` fault containment, `dmesg` + Tab completion, isolated `CR3` `ELF32` execution | PASS |
| `test_network_stack` | QEMU SLIRP `e1000` DHCP (`10.0.2.15`, GW `10.0.2.2`) & `ping 10.0.2.2` | PASS |
| `test_security_primitives` | `sectest`: NIST `SHA-256("abc")`, `csprng_bytes()` non-repeating entropy, PBKDF2 login/lock/unlock, `FS_MODE_PRIVATE` ACL denial for `guest`, brute-force throttling | PASS |
| `test_desktop_gui_boot_and_login` | Default GUI boot (`1024x768` Bochs VBE framebuffer), QMP `screendump`, Login `trios\n` -> Desktop | PASS |
| `test_desktop_apps_and_recovery_security` | QMP mouse-click walkthrough: pre-login Recovery opens & denies `Drop to CLI`, returns to Login, signs in, Tray Screenshot saves BMP & opens Image Viewer, Start -> Lock -> Unlock | PASS |

**Summary:** **34/34 passed** (`exit code 0`, run after all final code edits).

## 3. Visual Framebuffer Inspection
- Captured and visually inspected `1024×768` PNG screenshots of the **Login Screen** (`14:30`, `2026-12-16`, `e1000 Network: Online | Virtual QEMU`), **Desktop + My PC + Terminal** (5 pinned taskbar apps, active underline pill, `admin@trios:/$` prompt, full `sectest` quick-chip button), and **Image Viewer** rendering `shots/shot_1.bmp` (`160x120 24bpp BMP` zoomed 3×).
