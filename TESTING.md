# TriOS Testing

## How to run
| Command | What it does |
|---|---|
| `make test` | Builds, then runs `tests/run_tests.py`: 43 QEMU tests driven over QMP (keyboard, mouse, screendump) and the serial log |
| `python3 tests/run_tests.py -k <text>` | Runs only tests whose name contains `<text>` |
| `python tools/test_alex_bridge.py` | 45 host-side unit tests for the Alex bridge (routing, failover, plan validation, fast path, screen context, memory, data answers, vision guard, reminders, security alerts, web gateway, wire format, spoken acks). No network or keys needed |

Each QEMU test boots a private copy of `build/trios.img`, so tests never affect each other or the built image. CLI tests boot with `-fw_cfg name=opt/trios,string=cli`; GUI tests wait for `desktop: fb ready` on serial.

## Coverage map
| Area | Tests |
|---|---|
| Boot, keyboard, line editing, panic | `test_boot`, `test_boot_logo`, `test_keyboard`, `test_line_editing`, `test_exception_shows_panic`, `test_crash`, `test_reboot`, `test_halt` |
| Shell + Assembly library | `test_system_commands` (also `top`, `sysinfo`, `win`, `alex` outside the desktop), `test_history`, `test_calc`, `test_asm_commands` (also `cpuid` brand/hypervisor, `bench` with asm == C checks for blend and glyphs, `disasm` output and address bounds), `test_hexdump`, `test_dmesg_and_tab_completion` |
| Memory, paging | `test_memory_commands`, `test_paging_guard_page` |
| TRFS v2 | `test_files` (also `head`, `tail`, `wc`, `find`), `test_file_limit`, `test_fs_v2_folders`, `test_file_utilities_and_disk`, `test_disk_persistence` |
| Scheduler, Ring 3, ELF | `test_preemption` (also `top` shows a busy loop as busy), `test_sleeping_task`, `test_task_finishes`, `test_task_errors`, `test_many_tasks`, `test_ring3_syscalls`, `test_ring3_fault_isolation`, `test_elf32_exec` |
| Synchronization | `test_semaphores` (`semtest`: blocking, FIFO wake-up, killed waiter, value 2), `test_producer_consumer_tasks` (`sem` output, buffer fills, consumer keeps going, kill/restart loop leaves `mutex 1` and `empty + full = 5`) |
| Scheduling simulator | `test_sched_fcfs_sjf`, `test_sched_rr_priority`, `test_sched_preemptive` (demo Gantt charts and averages, idle gaps, tie rules, `q=N`, mid-burst preemption, 80-column wrap, bad input) |
| Network | `test_network_stack`, `test_firewall_blocks_ping` |
| Security | `test_security_primitives` (two FIPS SHA-256 vectors through the Assembly compression function), `test_v3_security_and_diagnostics` (measured boot, FIM baseline/tamper/detect, firewall rules, `diag`, `nice`) |
| Desktop GUI | `test_desktop_gui_boot_and_login`, `test_desktop_apps_and_recovery_security`, `test_desktop_taskmgr_sync_tab` (Alex opens Task Manager on a tab, clicks Sync and Start/Stop, slot pixels match the accent, `query:tasks` shows the producer blocked) |
| Alex assistant | `test_alex_assistant_executes_and_respects_lock` (a fake bridge on 127.0.0.1:8765 queues plans; checks the real Calculator result `40`, refusal of an unknown op, refusal while locked, window close and "not open", app tabs, live `query:tasks`/`query:windows`, screen context on each poll, reminder toast, dictation, `copy_from`, one spoken alert after a wrong unlock password, Terminal `alex` reaching the bridge) |

## Not covered automatically (manual checks)
- Session auto-lock (needs 5+ minutes idle): set Security Center > Accounts > 5 min, leave the desktop, expect the lock screen and `SESSION_EXPIRED` in `system/audit.log`.
- Drag-and-drop: drag a `.txt` row from My PC onto an open Text Editor window.
- Clipboard: `Ctrl+C` in Calculator, `Ctrl+V` in Terminal; `Ctrl+Alt+V` shows history.
- Virtual desktops and snapping: `Ctrl+Alt+Right`, `Alt+Left/Right`, or drag a title bar to a screen edge.
- Live Alex with real keys and microphone: see `ALEX_KEYS_SETUP.txt`.

## UI verification
After any layout change, capture `screendump` frames (see the GUI tests) and check for clipping, overlap and contrast in both themes, as `design.md` §7 requires.
