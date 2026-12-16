# Contributing to TriOS

1. **Read first:** `CLAUDE.md` (rules), `design.md` (all UI decisions), `architecture.md`, `HANDOFF.md`, and `SECURITY.md` before touching kernel or GUI code.
2. **Branch:** `feat/<topic>`, `fix/<topic>` or `docs/<topic>` from `main`. Never commit to `main` directly, never force-push.
3. **Build and test before every push:** `make clean && make && make test`. `main` must build with 0 warnings and pass every test. Python bridge changes also run `python tools/test_alex_bridge.py`.
4. **Kernel rules:** 32-bit cdecl for Assembly; no stdlib, exceptions, RTTI, floating point, SSE or 64-bit `/` `%`; `InterruptLock` around shared state; validate Ring-3 pointers with `vmm_is_user_accessible()`; `FS_MODE_*` hex constants only; `[[gnu::no_stack_protector]]` on `.user_text`; `build/kernel.bin` under 458,752 bytes.
5. **UI rules:** colors from `gfx_theme()` only; widgets from `kernel/gui/ui.h` (`ui_btn`, `ui_box`, `ui_bar`, `ui_scrollbar`); no new fonts or raw hex.
6. **Honesty rule:** never show a fake metric or a simulated feature. Unsupported values say `N/A` or `NOT IMPLEMENTED`; update the feature state table in `plan.md` (NOT STARTED → PLANNED → IN PROGRESS → IMPLEMENTED → TESTED → VERIFIED, or BLOCKED).
7. **Secrets:** API keys live only in the host `.env` (gitignored). Never put keys in `kernel/`, the disk image, tests or commits.
8. **Docs:** update `HANDOFF.md`, `plan.md`, `design.md`, `docs/current-state.md` and, where relevant, `SECURITY.md`, `TESTING.md`, `ROADMAP.md` in the same branch as the code.
9. **Commits:** describe the why; no AI attribution trailers.
