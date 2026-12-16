# TriOS Roadmap

States follow `plan.md`: NOT STARTED, PLANNED, IN PROGRESS, IMPLEMENTED, TESTED, VERIFIED, BLOCKED.
"BLOCKED" means the QEMU `i386` target or the 448 KB kernel budget prevents it without a larger redesign.

## Next (PLANNED)
| Item | Area | Notes |
|---|---|---|
| IPC message queues + `SYS_SBRK` | Kernel | Bounded per-task mailbox; user heap growth for ELF apps |
| Software watchdog | Kernel | PIT counter that panics with a dump when the desktop loop stops ticking |
| Crash dump to disk | Kernel | Panic writes registers + `klog` ring to a reserved LBA, Recovery shows it |
| Real-time FIM | Security | Hook `fs_write`/`fs_remove` for protected paths instead of on-demand scans |
| Tamper-evident audit log | Security | SHA-256 hash chain per entry |
| Recent files + search index | Desktop | Ring of opened paths; filename index for Search |
| Night light | Desktop | Warm tint applied in `fb_present` |
| Localization | Desktop | String table; the 8x16 font is ASCII-only, so non-Latin scripts are BLOCKED until a new font |

## Later (PLANNED, needs design)
| Item | Notes |
|---|---|
| Disk encryption (AES-XTS) | See SECURITY.md |
| Signed updates (Ed25519) | See SECURITY.md |
| RBAC / MAC labels | Extends `check_perm` |
| App capability manifests | Checked in `syscall.cpp` |
| Screen recording | Frame capture to BMP sequence; disk budget is 2 MB image, so short clips only |

## BLOCKED on target
| Item | Reason |
|---|---|
| Multi-monitor | Bochs VBE exposes one framebuffer |
| USB, ACPI power management | Large drivers; QEMU PS/2 + PIIX is the supported platform |
| KASLR, NX, SMEP/SMAP | Needs relocatable kernel and PAE paging |
| Loadable kernel modules | Needs relocation/linker in-kernel |
| HTTPS in Browser | Needs TLS library; exceeds kernel budget unless moved to the host bridge |
