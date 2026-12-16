# TriOS Security & Safety Audit Report

## 1. Audit Scope
- **Target:** TriOS virtual x86 bootloader, Assembly toolkit, kernel, compiler stack protection (`-fstack-protector-strong`), CSPRNG/auth (`sha256.cpp`, `auth.cpp`), PMM/VMM paging, ATA PIO + `TRFS v2`, TSS/Ring-3/`INT 0x80` syscalls, `ELF32` loader, Intel `e1000`/TCP/IP networking, GUI desktop/apps, shell, and QEMU test harness.
- **Web / Server Applicability:** TriOS runs standalone inside QEMU with **no** web server backend, SQL database, cloud storage buckets, or HTTP API endpoints. Client-side/OS security controls apply and are audited below.

## 2. Findings Ledger

| ID | Finding | Affected File | Severity | Status |
|---|---|---|---|---|
| SEC-01 | Unchecked VGA row/col bounds in `vga_write_at()` | `kernel/drivers/vga.cpp` | Medium | **Fixed** (bounds + `InterruptLock`) |
| SEC-02 | Unbounded `strcpy` into fixed buffers | `kernel/shell/shell.cpp`, `commands_files.cpp` | Medium | **Fixed** (bounded `shell_copy`) |
| SEC-03 | `a20_is_on` hardcoded byte restore; `bar_target` lacked clamp | `boot/stage2.asm` | Low | **Fixed** |
| SEC-04 | `heap_init()` lacked `BOOT_MAGIC` guard | `kernel/mm/heap.cpp` | Low | **Fixed** |
| SEC-05 | `cmd_ps()` lacked `InterruptLock` | `kernel/shell/commands_tasks.cpp` | Low | **Fixed** |
| SEC-06 | Stage 2 `print16` wrote to `COM1` without UART LSR check | `boot/stage2.asm` | Low | **Fixed** |
| SEC-07 | Syscall `SYS_WRITE` / `SYS_READ_FILE` pointer validation | `kernel/arch/syscall.cpp`, `kernel/mm/vmm.cpp` | High | **Mitigated** (`vmm_is_user_accessible()` enforces `PAGE_PRESENT \| PAGE_USER` on active `CR3`) |
| SEC-08 | `ELF32` segment overflow / kernel overwrite | `kernel/task/elf.cpp` | High | **Mitigated** (`ET_EXEC`, `EM_386`, bounds `0x50000000..0x50400000`, `256` KB cap, isolated `CR3`) |
| SEC-09 | Task stack overflow silent corruption | `kernel/task/task.cpp` | Medium | **Mitigated** (4 KB unmapped guard pages trap `#PF` + `CR2`) |
| SEC-10 | Ring-0 `hexdump` reads mapped memory in CLI shell | `kernel/shell/commands_memory.cpp` | Low (Design) | **Open (By Design)** — CLI shell runs in Ring 0 per `docs/vision.md` |
| SEC-11 | Login `Recovery` silently called `auth_login("admin", "trios")` | `kernel/gui/desktop.cpp`, `apps_sys.cpp` | **Critical** | **Fixed** (`recovery_standalone` read-only mode; `Drop to CLI` & `Reset User FS` require `auth_is_logged_in() && auth_is_admin()`; verified via QMP click test) |
| SEC-12 | `users.db`/`audit.log` used octal `060`/`064` (`0x30`/`0x34`) instead of `FS_MODE_PRIVATE` (`0x60`) & `audit_read_all()` lacked admin gate | `kernel/security/auth.cpp` | **High** | **Fixed** (`FS_MODE_PRIVATE`, admin gate in `audit_read_all()`, immediate `Throttled` on 3rd failure; verified via `sectest`) |
| SEC-13 | LCG salt PRNG & pre-seeded demo credentials (`admin`/`trios`, `guest`/`guest`) | `kernel/security/sha256.cpp`, `auth.cpp` | Medium | **Partially Fixed** — replaced LCG with SHA-256 + `RDTSC`/tick entropy CSPRNG (`csprng_bytes()`), verified via `sectest`; demo accounts remain seeded for semester-project login |
| SEC-14 | Plaintext `http://` only (no TLS 1.2/1.3 or X.509 validation in Browser) | `kernel/net/net.cpp`, `apps_user.cpp` | High (Untrusted WAN) | **Open (Documented)** — UI shows `[HTTP]` / `[HTTPS N/A]` warning; TLS/mbedTLS pending |
| SEC-15 | Missing compiler stack-smashing protection (`-fstack-protector-strong`) | `Makefile`, `kernel/arch/panic.cpp` | Medium | **Fixed** — enabled `-fstack-protector-strong` across kernel with `__stack_chk_guard` (`0x005A4E3Cu`) and `__stack_chk_fail()` panic (`gnu::no_stack_protector` scoped strictly to Ring-3 `.user_text` demo stubs) |

## 3. Verification Evidence
- Built with `clang++ -Wall -Wextra -fstack-protector-strong` and `ld.lld` (`0` warnings, `0` errors); `build/kernel.bin` = `168,500` bytes.
- Verified **34/34** automated QEMU tests passing (`make test`), including `test_security_primitives`, `test_ring3_syscalls`, `test_ring3_fault_isolation`, `test_desktop_gui_boot_and_login`, and `test_desktop_apps_and_recovery_security` (QMP click test confirming pre-login Recovery cannot exit to CLI).
