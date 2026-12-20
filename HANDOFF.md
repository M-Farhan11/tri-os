# TriOS Comprehensive Developer Handoff (`HANDOFF.md`)

> **Audience:** Hamza Ali, Akif Naveed, Farhan (M-Farhan11), Haider (Haider919), and any Cloud/CLI coding agent resuming development on **TriOS**.
> **Rule:** Never break `main`. Every change must keep `make clean && make && make test` passing (**43/43 tests**) and `python tools/test_alex_bridge.py` passing (**45/45**), with `0` compiler warnings (`-Wall -Wextra -fstack-protector-strong`).

---

## 1. Executive Project Status
- **Repository:** `https://github.com/M-Farhan11/tri-os.git`
- **Branch:** everything is merged into `main`. Feature work happens on `feat/*` / `fix/*` / `docs/*` branches and reaches `main` only after CI passes.
- **Current milestone:** virtual desktop OS with the Windows 11 UI, the Alex AI assistant (v2), the COAL Assembly performance work, and process synchronization + a CPU scheduling simulator, all **complete and verified** on QEMU (`qemu-system-i386`).
- **Build health:** `0` warnings, `0` errors; `build/kernel.bin` = **`355,832` bytes** of **`458,752`** allowed (~100 KB headroom).
- **Test health:** **43/43** QEMU + QMP tests (`make test`, also in GitHub Actions CI) and **45/45** Alex bridge unit tests.
- **What landed most recently (in order):**
  1. **Synchronization + scheduling (Haider, PRs #22-#29):** `TaskState::Blocked` with `task_block`/`task_unblock`; counting semaphores (`sem.cpp`, FIFO wake-up, no busy waiting); producer-consumer bounded buffer (`prodcons.cpp`) with an `on_kill` hook that gives back a killed task's mutex/permits; `sem` and `semtest` commands; `sched` simulator (FCFS, SJF, SRTF, Round Robin `q=N`, Priority both kinds, Gantt charts, best average); Task Manager **Sync** tab; Alex `app_tab:taskmgr,sync`.
  2. **Alex v2** (one commit per row of [ROADMAP.md](ROADMAP.md)): window/tab/desktop control, live system queries (`diag_query`), screen context + six-turn memory, instant fast path, pooled HTTPS, 100 ms busy polling.
  3. **COAL Assembly:** `asmlib/pixel.asm` (`asm_fill32`, `asm_blend_row`, `asm_glyph_blit`), `asmlib/sha256.asm`, `asm_rdtsc`; commands `bench`, extended `cpuid`, `disasm`.
  4. **Windows 11 UI (Hamza):** centered taskbar, Start menu, Settings Home dashboard, This PC Explorer with drives/tabs, readable HTTP/HTML Browser, HTTPS through the bridge's `/web` gateway, `rep movsd` blits.
  5. **Alex extras:** screen vision (QMP screenshot to Gemini), reminders, dictation into the Text Editor, `copy_from` clipboard, spoken security alerts, `alex <request>` Terminal command.
  6. **Rendering speed:** idle redraw once a second (idle CPU ~55% to ~14%), cursor-only repaint on mouse moves, wallpaper rows with `rep stosd`.
  7. **Shell:** `top`, `sysinfo`, `win`, `head`, `tail`, `wc`, `find`.
  8. **Fixes:** `grep` now checks read permission; idle time is no longer charged to the shell; web gateway pins the checked IP and rechecks every redirect; voice recorded at 8 kHz with an upload-sized speech-to-text timeout (slow uplinks).
- **Docs for the viva:** [viva-prep/](viva-prep/) (architecture, dependencies, user flows, features, contributions, all with Mermaid diagrams), [docs/viva.md](docs/viva.md). Run commands: [run.txt](run.txt).
- **Target execution model:** pure virtual QEMU machine (`-vga std`, PS/2 kbd/mouse, primary ATA PIO IDE, Intel `82540EM` `e1000` SLIRP NIC, QMP on `127.0.0.1:4444` for `make run`). Bare-metal hardware is out of scope.

---

## 2. Idea vs Implementation Coverage

| Idea / Component | Current reality | Pending / Gap |
|---|---|---|
| **Two-stage BIOS boot** | **Complete.** Non-destructive A20 check, splash + progress bar, E820 `BootInfo` at `0x500`, protected mode | Loading kernels > `458,752` B directly above 1 MB |
| **Assembly + C++ kernel** | **Complete.** 256-vector IDT (`CR2` on `#PF`), TSS `0x28`, stack canaries, 100 Hz PIT, `asmlib` (memory, string, math, cpu, pixel, sha256), `bench`, `disasm` | 64-bit long mode (NX/SMEP/SMAP) |
| **Memory & tasking** | **Complete.** PMM bitmap, 2-level paging, guard pages, 8 tasks with `nice` priorities, Blocked state, counting semaphores, producer-consumer demo, per-process `CR3` ELF32, 7 syscalls, idle-correct CPU accounting | `SYS_SBRK`, `waitpid`, IPC; semaphores are kernel-only (no syscall yet) |
| **Persistent storage** | **Complete (`TRFS v2`).** ATA PIO, LBA `1024+`, 64 slots, folders, UID + hex ACLs, `mtime`; integrity manifest at LBA `1000` | Files > 64 KB, > 64 slots |
| **Desktop GUI & WM** | **Complete.** Windows 11 shell (centered taskbar, Start, Search, notifications, calendar), drag/min/max/resize/snap, 4 virtual desktops, clipboard history, drag-and-drop, cursor fast path | Edge-resize (corner grip only) |
| **Native apps (13)** | This PC, Terminal, Browser, Settings (+Home), Task Manager (Processes + Sync tabs), Security Center, App Manager, Text Editor, Calculator, Recovery, Image Viewer, Alex, System Diagnostics | Scrollbar thumb drag |
| **Crypto & security** | **Complete for scope.** SHA-256 (compression in Assembly), HMAC, PBKDF2, CSPRNG, throttling, lock + auto-lock, audit log, measured boot, FIM, firewall, ACL-checked file commands | First-boot password setup (demo passwords kept for grading) |
| **Networking & Browser** | Intel `e1000`, Ethernet, ARP, IPv4, ICMP, DHCP, UDP, DNS, TCP/HTTP 1.x; HTTPS pages through the host `/web` gateway (public hosts only, redirects rechecked) | TLS inside the kernel; HTML/JS engine |
| **Alex AI assistant** | **Complete (v2).** Host bridge (Groq, then Gemini, then local rules), voice (push-to-talk, `--wake`), allowlisted guest ops, Allow/Deny for state-changing shell commands, audit, locked refusal, vision, reminders, dictation, copy, alerts | Ideas: per-app richer actions; see [ROADMAP.md](ROADMAP.md) "Next" |

---

## 3. File Inventory (161 tracked files)

- **Boot & linker:** [boot/stage1.asm](boot/stage1.asm), [boot/stage2.asm](boot/stage2.asm), [kernel/linker.ld](kernel/linker.ld), [Makefile](Makefile)
- **Assembly toolkit:** [asmlib/cpu.asm](asmlib/cpu.asm), [asmlib/math.asm](asmlib/math.asm), [asmlib/memory.asm](asmlib/memory.asm), [asmlib/string.asm](asmlib/string.asm), [asmlib/pixel.asm](asmlib/pixel.asm), [asmlib/sha256.asm](asmlib/sha256.asm)
- **Kernel arch & syscalls:** [kernel/kernel.cpp](kernel/kernel.cpp), `kernel/arch/` (`entry.asm`, `cpu.asm`, `gdt.asm`, `interrupts.asm`, `interrupts.cpp`, `paging.asm`, `ports.asm`, `switch.asm`, `panic.cpp`, `syscall.cpp`)
- **Memory:** `kernel/mm/` (`heap.cpp`, `pmm.cpp`, `vmm.cpp`)
- **Drivers & storage:** `kernel/drivers/` (`vga`, `serial`, `timer`, `keyboard`, `mouse`, `fb`, `rtc`, `pci`, `audio`, `ata`, `e1000`), [kernel/fs/ramfs.cpp](kernel/fs/ramfs.cpp) (TRFS v2)
- **Security, net, tasks, lib:** `kernel/security/` (`sha256.cpp`, `auth.cpp`, `integrity.cpp`), `kernel/net/` (`net.cpp`, `firewall.cpp`), `kernel/task/` (`task.cpp`, `elf.cpp`, `sem.cpp`, `prodcons.cpp`), `kernel/lib/` (`console.cpp`, `klog.cpp`, `parse.cpp`)
- **GUI & apps:** `kernel/gui/` (`font.cpp`, `gfx.cpp`, `ui.h`, `desktop.cpp`, `apps_user.cpp`, `apps_sys.cpp`, `assistant.cpp` (Alex client), `diagnostics.cpp`, `bootsplash.cpp`, `clipboard.cpp`)
- **Shell:** `kernel/shell/` (`shell.cpp`, `commands_system.cpp`, `commands_asm.cpp`, `commands_memory.cpp`, `commands_files.cpp`, `commands_tasks.cpp`, `commands_sched.cpp`, `disasm.cpp`)
- **Headers:** `kernel/include/*.h` (41 files)
- **Host tools (Python):** [tools/alex_bridge.py](tools/alex_bridge.py) (Alex bridge + `/web` gateway), [tools/test_alex_bridge.py](tools/test_alex_bridge.py), [tools/manifest.py](tools/manifest.py) (integrity manifest), [tests/run_tests.py](tests/run_tests.py) (QEMU suite), [scripts/setup.ps1](scripts/setup.ps1)
- **Docs:** [README.md](README.md), [run.txt](run.txt), [CLAUDE.md](CLAUDE.md), [design.md](design.md), [context.md](context.md), [architecture.md](architecture.md), [ai_assistant.md](ai_assistant.md), [ALEX_KEYS_SETUP.txt](ALEX_KEYS_SETUP.txt), [ROADMAP.md](ROADMAP.md), [plan.md](plan.md), [TESTING.md](TESTING.md), [SECURITY.md](SECURITY.md), [DEPENDENCIES.md](DEPENDENCIES.md), [CONTRIBUTING.md](CONTRIBUTING.md), [viva-prep/](viva-prep/), `docs/` (`viva.md`, `current-state.md`, `usage.md`, `team.md`, ...)

---

## 4. Environment, Build & Run Commands

Full copy-paste list: [run.txt](run.txt).

### Toolchain (Windows MSYS2 UCRT64 at `C:\msys64`)
`nasm`, `clang++` (`--target=i686-elf`), `ld.lld`, `llvm-objcopy`, `qemu-system-i386`, `make`, `python3`. Never compile the kernel with MSYS2 `g++` (it targets Windows PE).

### From Windows PowerShell
```powershell
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make clean && make'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make test'
& "C:\msys64\usr\bin\bash.exe" -c 'export PATH=/ucrt64/bin:/usr/bin:$PATH; make run'
python tools/test_alex_bridge.py
```

### Running Alex
1. Keys go in `.env` at the repo root (`GROQ_API_KEY`, `GEMINI_API_KEY`); see [ALEX_KEYS_SETUP.txt](ALEX_KEYS_SETUP.txt). `.env` is git-ignored and wins over stale Windows variables.
2. Optional mic: `python -m pip install sounddevice numpy`.
3. Terminal 1: `python tools/alex_bridge.py` (or `--wake` for "Hey Alex"). Terminal 2: `make run`.
4. In TriOS: sign in, click the Alex pill (`Ctrl+Alt+A`), or type `alex <request>` in the desktop Terminal.

### Default login & boot modes
- **Admin:** `admin` / `trios` (UID `0`). **Standard user:** `guest` / `guest` (UID `1`, denied `FS_MODE_PRIVATE` files and admin actions).
- **GUI vs CLI:** `make run` enters `desktop_run()`. QEMU `-fw_cfg name=opt/trios,string=cli` (used by the tests) enters `shell_run()`; type `desktop` to launch the GUI.

---

## 5. Known Issues, Sharp Edges & Critical Rules

1. **Ring-3 stack protector:** never remove `[[gnu::no_stack_protector]]` from `.user_text` functions (`commands_tasks.cpp`). Ring 3 reading `__stack_chk_guard` (supervisor-only `.data`) page-faults at once.
2. **ACL hex constants:** use `FS_MODE_DEFAULT` (`0x64`), `FS_MODE_PUBLIC` (`0x66`), `FS_MODE_PRIVATE` (`0x60`). Never C octal (`060` = `0x30`).
3. **Kernel cap (`MAX_KERNEL_BYTES = 458752`):** currently `355,832`. Keep heavy work out of the kernel (host bridge or `.elf` apps), or teach `stage2.asm` to load above 1 MB.
4. **No TLS in the kernel:** `net_http_get()` is plaintext HTTP/1.x. HTTPS pages go through the bridge `/web` gateway, which only fetches public addresses, connects to the exact IP it checked, and rechecks each redirect (max 5).
5. **No 64-bit `/` or `%`, no FPU/SSE, no standard library** (including `std::initializer_list`: `for (x : {a, b})` does not compile; use arrays).
6. **Keyboard:** US Set 1 only; numpad digits ignored.
7. **`"desktop: fb ready"`** must be printed only after the first `render_all(); fb_present();` so QMP screenshots never catch a half frame.
8. **Cursor fast path:** `move_cursor_only()` saves/restores the 10x15 patch under the cursor; if `gfx_draw_cursor` changes size, update `CUR_W`/`CUR_H` in `desktop.cpp`.
9. **Rendering under QEMU TCG:** a full frame is ~450M cycles, almost all of it the 3 MB present. Dirty-region present was measured and dropped: reading the RAM buffer back costs as much as copying it.
10. **Ephemeral TCP ports:** `net_http_get` uses a rolling local port (SLIRP drops a reused port within one tick).
11. **Integrity manifest:** `make` stamps LBA 1000 via `tools/manifest.py`; editing `stage2.bin`/`kernel.bin` afterwards makes `integrity` report MISMATCH (by design).
12. **Alex voice on slow internet:** speech-to-text uploads the recorded clip. On a bad link (packet loss, ~2-15 KB/s upload) Groq and Gemini time out and "Hey Alex" seems dead; the bridge log shows `speech-to-text failed: TimeoutError`. Audio is now 8 kHz with a size-scaled timeout, but a broken connection still needs fixing; typed requests keep working.
13. **Alex guardrails:** new guest ops must be allowlisted in both `alex_bridge.py` (plan validation) and `assistant.cpp` (`run_action`), with argument checks on both sides, audit for state changes, and refusal while locked. Screen vision must stay refused before sign-in (the login screen shows demo passwords). API keys never enter the kernel, disk image, tests or git.
14. **UI:** only `design.md`, `gfx_theme()` and `kernel/gui/ui.h`. No ad-hoc colors or widgets.
15. **Blocking:** `task_block()` and a `sem_wait()` that has to wait panic in the shell (task 0): it must always stay runnable. A task holding a semaphore must register an `on_kill` hook (see `prodcons.cpp`) so `kill` gives the permit back.
16. **Git policy:** small commits, one per feature; never force-push; no AI attribution trailers; `main` only moves to a CI-passed commit.

---

## 6. Pending Work & Next Recommended Tasks
1. **Planned kernel items** in [ROADMAP.md](ROADMAP.md) "Next": IPC message queues + `SYS_SBRK`, software watchdog, crash dump to disk, real-time FIM hooks, hash-chained audit log, recent files + search index, night light.
2. **TLS inside TriOS (optional):** BearSSL/mbedTLS + `csprng_bytes()` + X.509 roots, if the Browser must not depend on the host gateway.
3. **More GUI tests:** click-through tests for This PC file operations, Settings theme switches, and Browser fetches against a local `http.server`.
4. **Alex:** an automated `grep`-as-guest ACL test (verified by hand so far); richer per-app actions only with the guardrails in §5.13.
5. **Docs:** keep [docs/current-state.md](docs/current-state.md), [TESTING.md](TESTING.md), [ai_assistant.md](ai_assistant.md) and [viva-prep/](viva-prep/) in step with every feature change.
