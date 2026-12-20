# TriOS Roadmap

States follow `plan.md`: NOT STARTED, PLANNED, IN PROGRESS, IMPLEMENTED, TESTED, VERIFIED, BLOCKED.
"BLOCKED" means the QEMU `i386` target or the 448 KB kernel budget prevents it without a larger redesign.

## Alex v2 + COAL performance (IMPLEMENTED, one commit per line)

Order approved: A → B → D → E → C → F. Every row is one commit that builds with 0 warnings and passes tests.

| ID | Commit | Guardrail / test |
|---|---|---|
| A1 | Window control service (close, minimize, maximize, snap, focus, desktop switch) + Alex `window` op | QEMU test: Alex closes Calculator |
| A2 | App tab navigation service (Settings, Diagnostics, Security Center) + Alex `app_tab` op | QEMU test: Settings opens on Network |
| A3 | Live system queries (cpu, mem, disk, net, tasks, uptime, windows, security) + Alex `query` op | QEMU test: query returns task list |
| A4 | Screen context sent with each poll (focused app, tab, windows, desk, cpu, mem) | Bridge unit test: context in prompt |
| A5 | Data answers: query results sent back to the LLM for a natural spoken answer | Bridge unit test |
| A6 | Conversation memory (last 6 turns) for follow-ups | Bridge unit test |
| B1 | Instant local fast path for exact commands (no LLM) | Bridge unit test |
| B2 | Persistent HTTPS connections to Groq/Gemini | Live latency log |
| B3 | Adaptive guest polling (100 ms while the bridge is busy) | QEMU Alex test |
| B4 | Shorter end-of-speech silence, speak before guest execution when no result is needed | Live latency log |
| D1 | `asm_rdtsc` + `bench` command (C vs Assembly cycles) | CLI test |
| D2 | `asm_fill32` (`rep stosd`) for rectangle fills | bench + GUI tests |
| D3 | `asm_blend_row` integer alpha blending | bench equality check |
| D4 | SHA-256 compression in Assembly | `sectest` vectors |
| D5 | `asm_glyph_blit` text rendering | GUI tests |
| D6 | Extended `cpuinfo` (brand, cache, features, measured MHz) | CLI test |
| D7 | `disasm` command (common x86 opcodes) | CLI test decodes `memcpy` |
| E1 | Cursor-only redraw on mouse moves (save/restore the 10x15 patch under the cursor) | Screendump: fast-path frame equals the next full frame |
| E2 | Present only changed regions: measured and **dropped**. Under QEMU TCG, comparing or reading a shadow buffer costs as much as copying the whole 3 MB frame | `bench` measurements |
| E3 | Forced idle redraw 250 ms to 1 s; Alex changes mark the frame dirty at once. Wallpaper rows use `rep stosd` | Idle CPU 52-56% to 13-14% |
| C1 | On-demand screen vision (QMP screendump → Gemini), `look` intent | Bridge unit test |
| C2 | Timers and reminders (`remind`, Alex `remind` op) | CLI test |
| C3 | Dictation into Text Editor (Alex `type_text` op) | QEMU Alex test |
| C4 | Clipboard: Alex `copy_from` copies an app's result. Alex never reads the clipboard back | QEMU Alex test |
| C5 | Proactive security alerts spoken by Alex | Bridge unit test |
| F1 | `alex <request>` terminal command (desktop Terminal only) | CLI + QEMU Alex test |
| F2 | `win`, `top`, `sysinfo` commands (reuse A1/A3) | CLI test |
| F3 | `head`, `tail`, `wc`, `find` | CLI test |

Alex guardrails for every new op: allowlisted op names, argument validation in both bridge and kernel,
read-only ops run at once, state-changing ops (`window close`, kill, file writes) are audited, shell
commands outside the read-only list still need the Allow click, and nothing runs while locked.

## Synchronization + CPU scheduling (TESTED, one pull request per line)

Owner: Haider. Each row builds with 0 warnings and passes the full test suite.

| ID | Commit | Guardrail / test |
|---|---|---|
| S1 | `Blocked` task state, `task_block` / `task_unblock`; `ps`, `top`, Task Manager show it; the shell can never block | existing task tests |
| S2 | Counting semaphores: blocking `sem_wait`, FIFO `sem_signal`, stale waiter skipping, `semtest` | `test_semaphores` |
| S3 | Producer-consumer bounded buffer (`empty`, `full`, `mutex`) + `on_kill` hook that returns a killed task's permits | `test_producer_consumer_tasks` |
| S4 | `sem` command (one interrupts-off snapshot) | `test_producer_consumer_tasks` (kill/restart loop keeps `mutex 1`, `empty + full = 5`) |
| S5 | `sched` simulator: FCFS + SJF, Gantt chart, integer averages | `test_sched_fcfs_sjf` |
| S6 | Round Robin (`q=N`) + non-preemptive Priority, summary table and best average | `test_sched_rr_priority` |
| S7 | SRTF + preemptive Priority (strict preemption, unit-step merge) | `test_sched_preemptive` |
| S8 | Task Manager Sync tab (`design.md` widgets only) + Alex `app_tab:taskmgr,sync` | `test_desktop_taskmgr_sync_tab`, bridge routing tests |

The simulator never changes the real scheduler, which stays preemptive round robin with `nice` priorities.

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
