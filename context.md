# TriOS Deep Technical Context (`context.md`)

> **Use this file to prime any AI agent or developer** before editing code in TriOS. It captures every hidden invariant, global side effect, extension hook, and internal coupling across the repository so you can modify or add features safely without breaking the running OS.

---

## 1. Repository & Evolution Context
TriOS began as a minimal **32-bit x86 COAL teaching CLI kernel (`v1.0.0` / `v1.1.0`)** built by **Farhan (`M-Farhan11`)**, **Akif Naveed**, and **Hamza Ali**. Its core syllabus goals were:
- Custom 2-stage BIOS bootloader (`16-bit real mode` → `32-bit protected mode`, zero GRUB)
- Explicit x86 Assembly integrated via `32-bit cdecl` (`asmlib/*` + `kernel/arch/*`)
- Bare-metal PIC/IDT interrupts, keyboard driver, heap allocator, RAMFS, and 100 Hz preemptive round-robin scheduling.

On top of that untouched foundation, the codebase was systematically expanded into a **Virtual Desktop Operating System**:
- **Memory & Isolation:** 4 KB PMM bitmap (`E820`), 2-level 32-bit paging (`CR0.PG`), unmapped 4 KB stack guard pages, Ring-3 TSS (`0x28`), `INT 0x80` syscall gate with active-`CR3` pointer validation (`vmm_is_user_accessible()`), and per-process `CR3` `ELF32` execution.
- **Persistent Storage (`TRFS v2`):** Primary IDE ATA PIO (`0x1F0`) storing 64 hierarchical files/folders with UID ownership, hex ACLs, and timestamps at LBA `1024+`.
- **Crypto & Auth:** FIPS 180-4 SHA-256, HMAC-SHA256, PBKDF2 (`1000` iters), SHA-256/`RDTSC` CSPRNG, `users.db` + `audit.log` (`FS_MODE_PRIVATE`), login lockout throttling, and read-only pre-login Recovery mode.
- **Networking:** PCI enumeration (`0xCF8`/`0xCFC`), Intel `82540EM` (`e1000`) DMA TX/RX rings, Ethernet, ARP, IPv4, ICMP (`ping`), DHCP, UDP, DNS, and TCP HTTP/1.x (`net_http_get()`).
- **Desktop OS UI:** Bochs VBE (`0x1CE`/`0x1CF`) `1024x768x32` linear framebuffer + double buffer, PS/2 mouse IRQ 12, CMOS RTC clock, PC Speaker audio, hover/resize window manager, Taskbar/Start/Search/Notifications, and 11 native GUI apps + BMP Screenshot utility.

---

## 2. Hard Invariants (Break Any One = OS Crashes or Tests Fail)

| Invariant | Location | Why Breaking It Fails |
|---|---|---|
| `BOOT_MAGIC` (`0x4F495254`) at `0x00000500` | `boot/stage2.asm`, `include/bootinfo.h`, `mm/heap.cpp` | Struct size/offset mismatch corrupts E820 RAM map and triggers `heap_init()` panic |
| `Makefile` `MAX_KERNEL_BYTES = 458752` | `boot/stage2.asm`, `Makefile` | Real-mode INT 13h loads kernel into `0x10000..0x7FFFF` (`448 KB`) before PM jump |
| `-mgeneral-regs-only`, no `64-bit /` or `%` | `Makefile` (`CXXFLAGS`) | No SSE/FPU init in kernel and no `libgcc` linked; `udivdi3` link error or `#NM` trap |
| `-fstack-protector-strong` vs `.user_text` | `Makefile`, `arch/panic.cpp`, `shell/commands_tasks.cpp` | Kernel functions have stack canaries; **all Ring-3 functions inside `.user_text` must carry `[[gnu::no_stack_protector]]`** or they `#PF` reading Ring-0 `__stack_chk_guard` |
| `InterruptLock` around shared tables | `kernel/include/cpu.h`, `mm/`, `fs/`, `task/`, `vga/` | PIT IRQ 0 switches tasks every 10 ms anywhere interrupts are enabled |
| `EOI` sent **before** timer handler dispatch | `kernel/arch/interrupts.cpp` | If `task_switch` context-switches away from IRQ 0 before EOI, PIC masks IRQ 0 forever |
| `fw_cfg` (`0x510`/`0x511`) `opt/trios=cli` | `kernel/kernel.cpp`, `tests/run_tests.py` | Default QEMU boot runs `desktop_run()`; tests pass `opt/trios=cli` for serial CLI (`gui=False`) |
| Serial markers on GUI milestones | `kernel/gui/desktop.cpp`, `tests/run_tests.py` | `tests/run_tests.py` waits on `"desktop: fb ready"` (emitted **after** first `fb_present()`), `"desktop: login ok"`, `"desktop: locked"`, `"desktop: unlock ok"`, `"desktop: screenshot ok"`, `"desktop: recovery mode"` |
| `TRFS v2` permission byte format | `kernel/include/ramfs.h`, `kernel/fs/ramfs.cpp` | Uses hex nibbles (`0x60` private, `0x64` default, `0x66` public), **NOT** C octal |
| `vmm_is_user_accessible(addr, len)` | `kernel/mm/vmm.cpp`, `kernel/arch/syscall.cpp` | Must check every 4 KB page across `[addr, addr+len)` for `PAGE_PRESENT \| PAGE_USER` on **active `CR3`** before dereferencing |

---

## 3. How Internal Subsystems Connect (`Data & Control Flows`)

### A. Single Boot Entry -> Dual Runtime Mode
```text
BIOS MBR (0x7C00) -> Stage 2 (0x7E00: E820, A20, Splash, GDT, CR0.PE)
  -> entry.asm (0x100000: clear .bss, setup stack)
  -> kernel_main() (kernel/kernel.cpp):
       gdt_init -> serial_init -> vga_init -> interrupts_init -> timer_init -> keyboard_init
       heap_init -> pmm_init -> vmm_init(CR0.PG)
       ata_init -> rtc_init -> fs_init(TRFS v2) -> auth_init -> net_init(e1000+DHCP) -> task_init
       sti (cpu_enable_interrupts)
       IF fw_cfg_is_cli() == false:  desktop_run()  (blocks in GUI event loop; Recovery Drop-to-CLI returns)
       THEN/ELSE:                   shell_run()    (never returns; 'desktop' cmd calls desktop_run())
```

### B. GUI Console Sink Coupling (How GUI Terminal Shares the Real Kernel Shell)
- `kernel/lib/console.cpp` checks `console_set_sink(void (*fn)(char))`.
- When `nullptr`, `kprintf()` / `console_putc()` writes to VGA (`0xB8000`) + COM1 serial (`0x3F8`).
- When GUI Terminal executes a command (`term_exec_cmd` in `kernel/gui/apps_user.cpp`), it calls:
  ```cpp
  console_set_sink(term_sink);
  shell_exec_line(cmd);
  console_set_sink(nullptr);
  ```
- **Critical note:** If an app executes a command silently (`AppMgr` / `TaskMgr` running `mkelf apps/hello.elf`), pass a no-op sink `[](char){}` before `shell_exec_line()` and reset to `nullptr` immediately afterward.

### C. AuthUid Coupling Between Kernel CLI Mode & GUI Desktop Mode
- `auth_uid()` (`kernel/security/auth.cpp`) returns `users[active_idx].uid` when logged in, OR `0` (admin/kernel) when `!logged_in` (so standalone kernel CLI boot has full control).
- Because `!auth_is_logged_in()` causes `auth_is_admin()` to return `true` for CLI commands, **any GUI UI action exposed pre-login** (like standalone **Recovery**) MUST explicitly check **`auth_is_logged_in() && auth_is_admin()`** (as implemented in `apps_sys.cpp::click_recovery`).

### D. Event Loop & Polling (`desktop_run()` in `kernel/gui/desktop.cpp`)
Inside the main GUI loop (running as Task 0 / shell thread while preemptive background tasks can still execute on IRQ 0):
1. `if (exit_to_cli)` -> `fb_shutdown(); vga_init(); return;` (drops cleanly to `shell_run()`).
2. `net_poll()` -> drains Intel `e1000` RX descriptors, replies to ARP/ICMP echo requests automatically.
3. `mouse_poll(&mev)` -> reads IRQ 12 PS/2 packet ring buffer (`mouse.cpp`), routes drag/resize/overlay/window/icon clicks.
4. `keyboard_poll()` -> reads IRQ 1 ring buffer (`keyboard.cpp`), routes to Login, Global Search, or topmost focused window (`app_key`).
5. Periodic 25-tick refresh (`250 ms`) -> redraws live RTC clock, Task Manager ticks, etc.
6. Only calls `render_all()` + `fb_present()` when `dirty == true`, then sleeps cleanly with `cpu_wait()` (`sti; hlt`) so CPU stays idle instead of busy-spinning QEMU!

---

## 4. Exact Extension Recipes (Jump Straight Into Coding Safely)

### Recipe 1: Add a New CLI Shell Command
1. Add handler `void cmd_mycmd(const Args& args)` inside the relevant `kernel/shell/commands_*.cpp` file (using `kprintf`, `shell_copy`, `parse_u32` / `parse_i32`).
2. Append `{"mycmd", "usage", "description", min_args, cmd_mycmd}` to its `commands[]` table. `help` and GUI Global Search pick it up automatically via `shell_groups()`.

### Recipe 2: Add a New Native GUI App (for example, `AppId::Assistant`)
1. Append enum entry before `Count` in `kernel/include/desktop.h` (`AppId`).
2. Add icon enum entry in `kernel/include/gfx.h` (`IconId`) and draw case in `kernel/gui/gfx.cpp::gfx_draw_icon()`.
3. Add metadata `{AppId::..., "Title", IconId::..., def_w, def_h}` to `APP_META` in `kernel/gui/desktop.cpp`.
4. Adjust Start Menu (`mh`, icon grid) or pin it in `PINNED_APPS` in `desktop.cpp` and add desktop icon layout check (`init_icons()`).
5. Implement `draw_*`, `click_*`, `key_*` in `apps_user.cpp` or `apps_sys.cpp` (or a dedicated `kernel/gui/assistant.cpp` cleanly declared in `desktop.h`!) and wire it in `app_draw` / `app_click` / `app_key`. Keep all UI text crisp using `ui_btn`, `ui_box`, `ui_bar`, `ui_scrollbar`.

### Recipe 3: Add a New `INT 0x80` Syscall
1. Assign number in `kernel/include/syscall.h` (`SYS_*`).
2. Add `case` in `kernel/arch/syscall.cpp::syscall_dispatch(InterruptFrame* frame)`.
3. **Mandatory security rule:** Validate every user pointer argument with `vmm_is_user_accessible(ptr, len)`, clamp lengths, and never panic on bad user pointers (`frame->eax = 0xFFFFFFFFu`).

### Recipe 4: Add an Automated QEMU Test
1. Add `def test_myfeature(vm):` (CLI `opt/trios=cli` mode) or `def test_myfeature(qemu, image):` (`gui=True` + register name in `main()`'s tuple) inside `tests/run_tests.py`.
2. Reuse `vm.ready()`, `vm.run()`, `vm.wait_for()`, `vm.type()`, and `vm.move_and_click(x, y)`.

---

## 5. Current Open Items & Active Constraints Summary
- **No TLS 1.2/1.3 in Kernel (`SEC-14`):** Any HTTPS request (including Gemini/Groq API calls or HTTPS websites) must either go through a TLS library integration (`mbedTLS` / BearSSL + X.509) **or** be terminated on a Host Bridge service reachable from QEMU (`10.0.2.2:<port>` over SLIRP TCP or second serial channel).
- **Audio Hardware:** Currently only PC Speaker square waves (`audio_beep()` on `0x61`) exist. No microphone ADC or PCM audio codec (AC97/Intel HDA) driver exists in `kernel/drivers/` yet — host-assisted audio capture/TTS or adding QEMU `-device intel-hda` / `-device ES1370` is required for real voice I/O (detailed in [ai_assistant.md](ai_assistant.md)).
- **Window Scrollbars & Text Wrapping:** `ui_scrollbar` renders scroll tracks and apps provide `^`/`v` scroll buttons & keyboard arrows; smooth mouse-wheel/drag-thumb events are not wired in `mouse.cpp` (`IRQ 12` uses standard 3-byte PS/2 packets without IntelliMouse wheel byte).
