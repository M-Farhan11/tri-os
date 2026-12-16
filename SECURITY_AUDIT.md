# TriOS Security & Safety Audit Report

## 1. Audit Scope
- **Target:** TriOS bare-metal 32-bit x86 bootloader, Assembly toolkit, kernel, PMM/VMM paging, ATA PIO + `TRFS v2` storage, TSS/Ring-3/syscall dispatcher, `ELF32` loader, authentication (`sha256.cpp`, `auth.cpp`), Intel `e1000`/TCP/IP networking, GUI desktop/apps, shell, and test harness.
- **Web / API / Cloud Applicability:** TriOS has **no** web server backend, SQL database, HTTP API routes, or cloud object storage. OWASP Server Web/API rules (CORS, SQLi, SSRF, S3 buckets) do not apply; client-side/OS-level controls (authentication, password hashing, brute-force throttling, ACL isolation, memory protection, input validation, audit logging) apply and are audited below.
- **Important Caveat:** Passing 33 automated QEMU tests verifies deterministic behavior and regression safety in emulation; it does **not** certify physical hardware resistance or network TLS security.

## 2. Findings Ledger

| ID | Finding | Affected File | Severity | Status |
|---|---|---|---|---|
| SEC-01 | Unchecked VGA row/column bounds in `vga_write_at()` could write past `0xB8000` | `kernel/drivers/vga.cpp` | Medium | **Fixed** (added bounds + `InterruptLock`) |
| SEC-02 | Unbounded `strcpy` into fixed buffers (`history`, `words`, `replace_line`, `store_line`) | `kernel/shell/shell.cpp`, `commands_files.cpp` | Medium | **Fixed** (replaced with bounded `shell_copy`) |
| SEC-03 | `a20_is_on` hardcoded restoring `0x54` at `0x0500` and left `0xFF` at `0x100500`; `bar_target` lacked clamp | `boot/stage2.asm` | Low | **Fixed** (saved/restored both bytes; clamped `bar_target`) |
| SEC-04 | `heap_init()` lacked independent `BOOT_MAGIC` guard | `kernel/mm/heap.cpp` | Low | **Fixed** (added `BOOT_MAGIC` panic guard) |
| SEC-05 | `cmd_ps()` iterated task table without `InterruptLock` | `kernel/shell/commands_tasks.cpp` | Low | **Fixed** (added `InterruptLock`) |
| SEC-06 | Stage 2 `print16` wrote to `COM1` without checking UART LSR transmitter-ready bit | `boot/stage2.asm` | Low | **Fixed** (added bounded `0x3FD` bit 5 poll) |
| SEC-07 | Syscall `SYS_WRITE` pointer validation against Ring-3 arbitrary kernel read | `kernel/arch/syscall.cpp`, `kernel/mm/vmm.cpp` | High | **Mitigated** (`vmm_is_user_accessible()` enforces `PAGE_PRESENT | PAGE_USER` on active `CR3` PDE+PTE + `256` B cap) |
| SEC-08 | `ELF32` header/segment integer overflow or kernel address overwrite | `kernel/task/elf.cpp` | High | **Mitigated** (`ET_EXEC`, `EM_386`, bounds `0x50000000..0x50400000`, `256` KB cap, isolated `CR3`) |
| SEC-09 | Task stack overflow silent corruption | `kernel/task/task.cpp` | Medium | **Mitigated** (4 KB unmapped guard pages trap with `#PF` + `CR2`) |
| SEC-10 | Ring-0 `hexdump` reads mapped addresses when running CLI shell in Ring 0 | `kernel/shell/commands_memory.cpp` | Low (Design) | **Open (By Design)** — CLI shell runs in Ring 0 per `docs/vision.md` |
| SEC-11 | Login Screen `Recovery` button silently called `auth_login("admin", "trios")` and opened Recovery with full admin desktop access | `kernel/gui/desktop.cpp`, `kernel/gui/apps_sys.cpp` | **Critical** | **Fixed** (replaced with isolated `recovery_standalone` read-only window; `Drop to CLI` and `Reset User FS` now require `auth_is_logged_in() && auth_is_admin()`) |
| SEC-12 | `save_users()` and `audit_log()` passed C octal `060`/`064` (`0x30`/`0x34`) instead of `FS_MODE_PRIVATE` (`0x60`), making `system/audit.log` readable by standard users, and `audit_read_all()` lacked admin gate | `kernel/security/auth.cpp` | **High** | **Fixed** (switched both files to `FS_MODE_PRIVATE` `0x60`, enforced admin check in `audit_read_all()`, and returned `Throttled` immediately on 3rd failed login attempt; verified via `test_security_primitives`) |
| SEC-13 | Default seeded demo credentials (`admin`/`trios`, `guest`/`guest`) & LCG+tick salt PRNG | `kernel/security/auth.cpp` | Medium | **Open (Documented)** — suitable for local emulator demo; production requires first-boot password setup and hardware CSPRNG (`RDRAND`/entropy pool) |
| SEC-14 | Plaintext `http://` only; no TLS 1.2/1.3, certificate pinning, or CSPRNG in networking/browser | `kernel/net/net.cpp`, `kernel/gui/apps_user.cpp` | High (For untrusted WAN) | **Open (Planned)** — Browser shows explicit `HTTP` vs missing TLS status; do not enter secrets over HTTP; integrate reviewed TLS library + CSPRNG |
| SEC-15 | Missing compiler stack canaries (`-fstack-protector-strong`) & `x86_64` NX/SMEP/SMAP | `Makefile`, `kernel/arch/` | Medium | **Open (Planned)** — planned hardening step |

## 3. Verification Evidence
- Built with `clang++ -Wall -Wextra` and `ld.lld` (`0` warnings, `0` errors); `build/kernel.bin` = `143,048` bytes.
- Verified **33/33** automated QEMU tests passing (`make test`), including:
  - `test_security_primitives` (`sectest`: NIST FIPS 180-4 `SHA-256("abc")` vector via `ct_equal`, admin login/lock/unlock, `guest` ACL denial on `system/audit.log` & `system/users.db`, 3-attempt brute-force `LoginResult::Throttled`).
  - `test_paging_guard_page`, `test_ring3_syscalls`, `test_ring3_fault_isolation`, `test_elf32_exec`, `test_fs_v2_folders`, `test_disk_persistence`, `test_network_stack`, `test_desktop_gui_boot_and_login`.
- **Untested GUI Edge Paths:** Interactive click-through of `Recovery` standalone mode after SEC-11 fix relies on code review of `desktop.cpp` and `apps_sys.cpp`; automated QMP mouse-click tests for every GUI dialog remain pending.
