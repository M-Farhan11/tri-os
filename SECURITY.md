# TriOS Security Model

Each control below names the threat it answers, the trust boundary it guards, where it is implemented, how it is tested, and what it does **not** do. A control is only listed as implemented when code enforces it at runtime; everything else is in the "Not implemented" table with the reason.

Trust boundaries in TriOS:
1. **Ring 3 → Ring 0** (`INT 0x80`, page faults): user ELF programs vs kernel.
2. **User → User** (TRFS ACLs, auth): `guest` vs `admin`.
3. **Network → Kernel** (e1000 RX path, firewall).
4. **Disk → Kernel** (bootloader/kernel image, TRFS contents at rest).
5. **Assistant → OS** (Alex plans arriving over HTTP from the host bridge).

## Implemented controls

| Control | Threat | Boundary | Implementation | Test | Limits |
|---|---|---|---|---|---|
| Paging + U/S bits, per-process CR3 | User program reads/writes kernel memory | 1 | `kernel/mm/vmm.cpp`, `kernel/task/elf.cpp` | `test_ring3_fault_isolation`, `test_elf32_exec` | No NX (32-bit non-PAE paging has no XD bit); no SMEP/SMAP |
| Ring-3 pointer validation | Syscall passes a kernel pointer to read/write | 1 | `vmm_is_user_accessible()` in `kernel/arch/syscall.cpp` | `test_ring3_syscalls` | Checks page flags, not object ownership |
| Stack canaries + guard pages | Stack overflow overwrites return addresses | 1 | `-fstack-protector-strong`, guard pages in `task.cpp` | `test_paging_guard_page` | Canary is per-boot, not per-task |
| PBKDF2 password store | Offline cracking of `users.db` | 2/4 | `kernel/security/auth.cpp` (PBKDF2-HMAC-SHA256, 16-byte salt, 1000 iterations) | `test_security_primitives` | 1000 iterations is low for real hardware; demo passwords are seeded |
| Login throttling | Online password guessing | 2 | `auth.cpp` lockout after repeated failures | `test_security_primitives` | Counter is in RAM: a reboot resets it |
| File ACLs (owner/other, hex modes) | Standard user reads private files | 2 | `check_perm` in `kernel/fs/ramfs.cpp` | `test_desktop_apps_and_recovery_security` | Two principals only (owner/other) plus admin override; no groups |
| Audit log | Actions cannot be reconstructed after an incident | 2 | `system/audit.log` (`FS_MODE_PRIVATE`), `audit_log()` | Alex + FIM tests read it | Not tamper-evident (no hash chain); admin can edit it |
| Session expiry (auto-lock) | Unattended signed-in desktop | 2 | `desktop.cpp` main loop, `SESSION_EXPIRED` audit entry; Security Center > Accounts sets 0/5/10/30 min | Manual (needs 5+ min idle) | Desktop only; CLI sessions never expire |
| Measured boot | Bootloader or kernel image modified on disk | 4 | `tools/manifest.py` writes SHA-256 of stage2 + kernel code to LBA 1000; `kernel/security/integrity.cpp` re-hashes at boot | `test_v3_security_and_diagnostics` | **Hashed, not signed**: an attacker who can rewrite the disk can rewrite the manifest too. Detects accidental/naive tampering only. No TPM |
| Runtime kernel code check | Kernel `.text`/`.rodata` patched in memory | 1 | `integrity_verify()` re-hashes the read-only region against the boot measurement | `integrity` command test | On-demand only; code that runs in Ring 0 can patch the checker |
| File integrity monitoring | Silent changes to `system/` and `apps/` | 2/4 | `fim_baseline()` (admin) stores SHA-256 per file in `system/fim.db` (`FS_MODE_PRIVATE`); `fim_scan()` reports created/modified/deleted and logs `FIM_VIOLATION` | `test_v3_security_and_diagnostics` | Scan is on demand (Security Center / `fim`), not real-time; `audit.log` and `fim.db` themselves are excluded |
| Firewall | Unwanted inbound/outbound packets | 3 | `kernel/net/firewall.cpp`, hooked in `send_ipv4` and `handle_ipv4`; 8 rules, first match wins, default allow; admin-only edits persisted to `system/firewall.rules` | `test_firewall_blocks_ping`, `test_v3_security_and_diagnostics` | Stateless; matches protocol, remote port and remote IP only; ARP/DHCP broadcasts bypass it |
| Alex restricted service | Prompt injection makes the assistant run destructive commands | 5 | `kernel/gui/assistant.cpp`: op allowlist, argument validation, read-only command allowlist, Allow/Deny approval bar for anything else, refusal while locked/logged out, `ALEX_*` audit records; the host bridge validates plans again (`validate_plan`) | `test_alex_assistant_executes_and_respects_lock`, `tools/test_alex_bridge.py` | Bridge traffic is plain HTTP on the QEMU SLIRP link (host loopback only) |
| API key isolation | LLM keys leak through the disk image or repo | 4/5 | Keys live only in host `.env` (gitignored), read by `tools/alex_bridge.py`; bridge binds 127.0.0.1 | `git check-ignore .env` | Anyone with host access can read `.env` |
| Clipboard privacy | Other apps read copied secrets | 2 | `kernel/gui/clipboard.cpp`: only the focused app may paste; text that looks like a secret skips history and is wiped after 30 s; history size 0/5/10 | Manual | Secret detection is keyword-based |

## Not implemented (tracked in ROADMAP.md)

| Feature | Why not yet | What it needs |
|---|---|---|
| Disk encryption | ATA path has no crypto layer; no AES in the kernel | AES-XTS sector layer, key derived from the login password with PBKDF2, key held only in RAM |
| Signed updates | No update channel and no public-key crypto | Ed25519 verify + embedded public key; signed package format |
| Secure Boot (signature) | BIOS boot has no root of trust | UEFI Secure Boot or a signed manifest checked by stage 2 |
| KASLR | Flat kernel binary linked at 1 MB | Relocatable kernel + randomised load address in stage 2 |
| MAC / RBAC | ACLs only know owner/other/admin | Role table + label checks in `check_perm` and syscalls |
| App permissions / sandbox | ELF programs get every syscall | Per-program capability manifest checked in `syscall.cpp` |
| NX / SMEP / SMAP | Needs PAE paging and CPU feature setup | PAE page tables, CR4 bits |

## Reporting

This is a semester project; report issues to the team (see `plan.md` §8).
