# TriOS Design System & Engineering Design Specification (`design.md`)

> **Mandatory Reference:** This document defines the **single authoritative visual, UX, component, and system design standard** for TriOS. Per [CLAUDE.md](CLAUDE.md), all UI work, new apps (including **"Alex"**), and visual modifications must follow `design.md` strictly rather than inventing ad-hoc colors, layouts, fonts, or parallel widget helpers.  
> For low-level architectural background and initial CLI decisions, see [architecture.md](architecture.md) and [docs/design.md](docs/design.md).

---

## 1. Visual Identity & Product Mode

- **Surface Mode:** **Operate** (Desktop Operating System: clarity, scanability, earned familiarity modeled on **Windows 11** and **Ubuntu**, zero decorative clutter).
- **Virtual Execution Floor:** Every pixel renders cleanly inside QEMU `1024×768×32` linear framebuffer (`qemu-system-i386`, `-vga std`) without GPU shaders, floating-point math, or external CSS/font engines.
- **Honesty Principle:** Controls must perform real OS actions and report authentic system state (`[HTTP]` vs `[HTTPS N/A]`, `TRFS v2` disk KB, `e1000` IP, actual PBKDF2/ACL rejections). Never display fake metrics or decorative spinners.

---

## 2. Color System & Theme Tokens ([kernel/include/gfx.h](kernel/include/gfx.h), [kernel/gui/gfx.cpp](kernel/gui/gfx.cpp))

All colors are **32-bit `0xAARRGGBB` ARGB** integers defined in `dark_theme` and `light_theme`. **Never hardcode raw widget colors inside apps** — always read `const Theme& t = gfx_theme();` (except crisp pure white `0xFFFFFFFF` on filled `primary`/`danger`/`accent` buttons and black `0xFF000000` for cursor/text shadows).

### Semantic Palette Table

| Token | Dark Theme (`is_dark = true`) | Light Theme (`is_dark = false`) | Purpose |
|---|---|---|---|
| `bg_top` / `bg_bottom` | `0xFF0A1428` / `0xFF112A46` | `0xFFBAE6FD` / `0xFF60A5FA` | Default Windows 11 Bloom desktop gradient |
| `surface` | `0xFF202020` | `0xFFF8FAFC` | Window body, popovers, login card |
| `surface_alt` | `0xFF2B2B2B` | `0xFFE2E8F0` | Toolbars, sidebars, inputs, tray chips |
| `surface_hover` | `0xFF383838` | `0xFFCBD5E1` | Interactive hover & active subtle fill |
| `border` | `0xFF3A3A3A` | `0xFFCBD5E1` | 1 px neutral panel & button borders |
| `border_focus` | Synced with `accent` | Synced with `accent` | Focused inputs, active windows, hovered outlines |
| `text` | `0xFFF3F3F3` | `0xFF0F172A` | Primary readable text (>= 4.5:1 contrast) |
| `text_muted` | `0xFFA6A6A6` | `0xFF475569` | Secondary labels, hints, headers |
| `accent` | User-selectable (default `0xFF0078D4`) | Default `0xFF2563EB` | Primary actions, selection, active underline |
| `taskbar` / `taskbar_border` | `0xFF1C1C1C` / `0xFF303030` | `0xFFE2E8F0` / `0xFFCBD5E1` | Bottom 48 px taskbar & 1 px top edge |
| `title_active` / `title_inactive` | `0xFF1F1F1F` / `0xFF171717` | `0xFFF1F5F9` / `0xFFE2E8F0` | Focused vs unfocused 28 px window titlebar |
| `danger` | `0xFFEF4444` | `0xFFDC2626` | Close `X`, Delete, Power Off, errors |
| `success` | `0xFF22C55E` | `0xFF16A34A` | Passed checks, Security OK, `[LOCAL]` badge |
| `warning` | `0xFFF59E0B` | `0xFFD97706` | Unencrypted `[HTTP]` warning, notices |

### Customizable Accent & Wallpaper Presets (`Settings -> Display`)
- **Accent Swatches (`gfx_set_accent`):** Blue `0xFF3B82F6`, Ubuntu Orange `0xFFE95420`, Emerald Green `0xFF10B981`, Violet `0xFF8B5CF6`.
- **Wallpapers (`gfx_set_wallpaper(0..3)`):** `0` Indigo (`0x0B132B -> 0x1C2541`), `1` Ocean Teal (`0x0F2027 -> 0x2C5364`), `2` Slate (`0x1E293B -> 0x312E81`), `3` Ubuntu Aubergine (`0x2C001E -> 0x772953`), each topped with two crisp translucent geometric overlays (`gfx_alpha_rect`).

---

## 3. Typography & Bitmap Metrics ([kernel/gui/font.cpp](kernel/gui/font.cpp))

- **Standard UI / Data Font (`scale = 1`):** Fixed `8×16` pixels (`FONT_W = 8`, `FONT_H = 16`), derived from `font8x8[95][8]` covering printable ASCII `0x20..0x7E` with clean vertical pixel doubling.
- **Heading / Clock Font (`gfx_draw_text_2x`, `scale = 2`):** `16×32` pixels (`TriOS`, Lock/Login clock, Settings section titles, Browser welcome title, Calculator display).
- **Overflow Prevention:** Every bounded control MUST pass `max_chars` (e.g., `(w - 8) / FONT_W` in `ui_btn`, `(cw - 28) / FONT_W` in lists) so text never spills past button or window clip bounds.
- **Desktop Icon Labels:** Single line when `gfx_text_width(name) <= 80`; automatically splits at space into two centered drop-shadowed lines (`iy + 42` & `iy + 57`) for multi-word apps (`Task Manager`, `Security Center`, `App Manager`, `Text Editor`, `Image Viewer`).

---

## 4. Shared Component Library ([kernel/gui/ui.h](kernel/gui/ui.h))

**Rule:** Never build custom duplicate buttons, text inputs, meters, or scrollbars in individual apps. Always reuse the shared immediate-mode primitives:

1. **`ui_btn(x, y, w, h, label, primary=false, danger=false, active=false)`**
   - Border radius `3 px`. Standard height `24 px` inside apps (`26 px` for modal/footer CTAs, `30 px` on Taskbar).
   - Automatic hover feedback driven by `ui_set_cursor(ms.x, ms.y)` in `render_all()`: switches neutral buttons to `t.surface_hover` + `t.border_focus`, and outlines hovered `primary`/`danger` buttons with `0xFFFFFFFF`.
2. **`ui_box(x, y, w, h, text, focused, masked=false)`**
   - Radius `3 px`, `t.surface_alt` fill, switches border to `t.border_focus` when focused, tails overflowing long input horizontally, renders `2 px` `t.accent` caret when `focused == true`, masks characters with `'*'` for passwords.
3. **`ui_bar(x, y, w, h, pct, fill)`**
   - Radius `2 px` track (`t.surface_alt`, `t.border`) with clamped `0..100%` `fill` meter (used for Disk, RAM, Volume).
4. **`ui_scrollbar(x, y, h, offset, visible, total)`**
   - `8 px` wide scrollbar track with proportional `t.accent` thumb (`min 14 px`), auto-hidden when `total <= visible`. Paired with `^` / `v` buttons or arrow keys.
5. **Icon Rasterizer (`gfx_draw_icon(x, y, size, IconId)`):**
   - Author all icons (`Folder`, `File`, `MyPC`, `Terminal`, `Browser`, `Settings`, `TaskMgr`, `Security`, `AppMgr`, `Editor`, `Calc`, `Recovery`, `ImageViewer`, `Screenshot`, `Lock`, `Search`, `Bell`, `Net`, `Audio`, `Power`, `User`) centrally in `kernel/gui/gfx.cpp`. No emoji or Unicode glyph stand-ins.

---

## 5. Desktop, Window & App Layout Grid

### Screen Geometry (`1024 × 768`)
- **Desktop Work Area:** `x: 0..1024`, `y: 0..720` (`fb_height() - TASKBAR_H`).
- **Desktop Icon Grid:** Column stride `92 px`, row stride `96 px`, starting at `(20, 20)` (`6` rows per column), `32×32` icons inside `82×76` hover/selection boxes.
- **Taskbar (`TASKBAR_H = 48 px`, `y: 720..768`):**
  - Left telemetry cluster (`152×34` at `x=8`): live `TriOS <free>MB` RAM & `e1000` connection status (click opens Diagnostics).
  - Centered dock (`x=240..768`): `Start` (`36×32` 4-pane logo), rounded `Search` pill (`128×32`), **Alex pill** (`66×32` with `2 px` live bridge strip), `5` Pinned Quick-Launch icons (`My PC`, `Terminal`, `Browser`, `Settings`, `Image Viewer`) + running unpinned app icons (`34×32`, active `3 px` `t.accent` / `2 px` muted underline).
  - Right System Tray (`x=776..1016`): `Desk N` switcher (`54×32`), `Net`, `Audio`, `Screenshot`, `Bell`, stacked `HH:MM` / `MM/DD` clock (`64×36`).

### Window Anatomy (`kernel/gui/desktop.cpp`)
- **Drop Shadow:** Dual translucent pass (`+4px @ alpha 55`, `+2px @ alpha 45`).
- **Frame:** `4 px` rounded rect (`t.surface`), `1 px` border (`t.border_focus` if top Z-order, else `t.border`).
- **Titlebar (`TITLE_H = 28 px`):** Left `16×16` app icon (`+8, +6`), title (`+30, +6`), right-aligned window buttons (`24×20` step `28 px`: `_` Minimize, `[]` Maximize/Restore, `X` Close in `danger`).
- **Client Clip Rect:** `(w.x + 1, w.y + 29, w.w - 2, w.h - 30)` enforced via `gfx_set_clip()` before invoking `app_draw()`.
- **Snapping:** Releasing a titlebar drag at the left/right screen edge snaps to that half (`512×720`); at the top edge it maximizes. Dragging a snapped window restores its floating size under the pointer. `Alt+Left/Right/Up/Down` do the same from the keyboard.
- **Resize Grip:** `16×16` hit zone at bottom-right with 3 diagonal grip dots (`min 320×220`, clamped inside screen above taskbar).

### Overlay Panels
- **Start Menu (`520×496`, centered above Taskbar):** live Search box, `Pinned` 6-column grid + `All apps >` toggle, `Recent` real `TRFS v2` entries, and bottom profile + `Lock` / `Logout` / `Power` (`Recovery`, `Restart`, `Shut Down`) footer.
- **My PC (`720×460`):** Multi-tab header (`This PC`, `+`) -> Nav & Breadcrumb bar (`<`, `>`, `^`, `R`, `Search This PC`) -> Command Ribbon (`+File`, `+Dir`, `Copy`, `Cut`, `Paste`, `Ren`, `Del`, `Sort`, `Details`) -> `148 px` Tree Sidebar (`ui_nav_item`) + **This PC** Drives Overview (`Local Disk (C:)` + `RAM Table (R:)` capacity cards + Pinned folders) or live Directory/Search list.
- **Settings (`700×520`):** User profile + live `"Find a setting"` box + `ui_nav_item` category rail (`Home` default dashboard with `Recommended settings`, live `Firewall`/`Auto-Lock` toggles via `ui_toggle`, Storage/RAM meters, and clickable wallpaper/theme swatches, plus 11 full system tabs).
- **Global Search (`440×340`):** Live case-insensitive filter across Apps, `TRFS v2` files/dirs, Settings tabs, and Shell commands.
- **Notification Center (`300×280`) & RTC Calendar (`220×120`):** Anchored cleanly bottom-right above Tray (`fb_height() - TASKBAR_H - h - 6`).
- **Clipboard History (`380×300`, centered above taskbar, `Ctrl+Alt+V`):** up to 6 entries as `ui_btn` rows (click = copy again), privacy note in `t.text_muted`, retention `Off / 5 / 10`, `Clear` (`danger`).
- **Drag ghost:** `t.surface` at alpha `220` with `t.border_focus` outline, `File` icon + file name, offset `(+14, +10)` from the cursor.
- **Desktop Context Menu (`160×186`):** 6 items (`Open My PC`, `Open Terminal`, `New Folder`, `Take Screenshot`, `Personalize`, `Lock Screen`), clamped inside viewport bounds.

### Login & Lock Screens
- Full-screen wallpaper (dark dimmed overlay `alpha 150` on Lock Screen), centered top RTC `HH:MM` (`2×`) + `YYYY-MM-DD`, centered modal card (`380×326` Login / `380×250` Lock), user selector pills, masked password box, `Sign In` / `Unlock` primary CTA, actionable error slot (`Too many attempts. Wait Ns`), pre-login power strip (`Recovery` read-only isolated window, `Restart`, `Power Off`), and bottom hardware/network status line.

---

## 6. App-Specific Layout Rules

- **My PC (`720×460`):** Top storage usage banner -> `114 px` left `Places` sidebar + right `Up` / Path / Search bar -> Action toolbar (`+File`, `+Dir`, `Copy`, `Cut`, `Paste`, `Ren`, `Del`, `Sort`, `Prop`) -> `NAME | SIZE | ACL` scrollable file table + optional `Properties` card.
- **Terminal (`680×420`):** Top quick-command chips (`ls`, `mem`, `ps`, `net`, `dmesg`, `sectest`, `help`, `68×22` step `72`) + `^`/`v` scroll -> dark `#0B101B` log viewport with `ui_scrollbar` and `#38BDF8` cyan command prompts -> `<user>@trios:/<cwd>$ ` input box + `Run` / `Clear`. Supports `Up`/`Down` history and `Tab` completion.
- **Browser (`760×480`):** Tab strip (`Home`, `+`, `x`) -> `< > Rel [URL / Search] Go BM Save Hist` -> Viewport (`about:home` Start Page with `example.com`, `info.cern.ch`, `Live Weather`, `Web Search` OR readable HTML-parsed page with `301/302` redirects, clickable links strip, and `ui_scrollbar`) -> Bottom bar (`Bookmarks`, `Clear Data`, `[LOCAL]` / `[HTTP]` / `[HTTPS->Bridge]` / `[HTTPS N/A]` protocol indicator, status text, `^`/`v` scroll).
- **Image Viewer (`580×420`):** Path box + `Open` + `Capture Screen` -> centered BMP canvas scaling uncompressed 24-bit `.bmp` cleanly (`3×`/`2×`/fit) -> `WxH 24bpp BMP` footer.
- **Alex (`540×400`):** Header (`IconId::Assistant`, bridge status text, `[GEMINI]` / `[GROQ]` / `[LOCAL]` provider badge in the `[HTTP]` pill grammar, `Listen` primary button) -> transcript (user lines `t.accent`, Alex lines `t.text`, action lines `t.text_muted`, errors `t.danger`) with `ui_scrollbar` -> approval bar for non-read-only commands (`Run: <cmd>` + `Allow` primary / `Deny` danger) -> `ui_box` input + `Send`. See [ai_assistant.md](ai_assistant.md).
- **System Diagnostics (`780×520`):** Left tab rail (`116×24` `ui_btn`, step `28`: Overview, Processes, Hardware, Storage, Network, Kernel, Security, Report) -> Overview: four metric tiles with 60-sample sparklines in `t.accent`, refresh `1s / 2s / 5s` -> Processes table with `-`/`+` priority and `End Task` (`danger`). Unsupported metrics print `N/A`, never `0`.
- **Security Center (`780×520`):** Same tab rail (Overview, Integrity, Firewall, Events, Accounts, Roadmap). Each control is a row: name (`t.text`), status pill (`128×20`, `t.surface_alt` fill, border+text `t.success` ACTIVE / `t.danger` ALERT / `t.warning` OFF / `t.text_muted` NOT IMPLEMENTED), detail (`t.text_muted`). Row stride `26 px`.
- **Settings (`700×520`) → Keyboard:** shortcut table (name, current combo, `Change` `72×22`, row stride `24`); `Change` captures the next combo with a modifier, `Esc` cancels.

### Boot Splash (`kernel/gui/bootsplash.cpp`)
- Vertical gradient `t.bg_top -> t.bg_bottom`, 4-pane TriOS mark (accent / success / warning / danger), `TriOS` in `2×` font, version line in `t.text_muted`, `ui_bar` progress (one step per real init stage, no timers), stage log lines prefixed `[  OK  ]` (`t.success`), `[ FAIL ]` (`t.danger`), `[  ..  ]` (`t.text_muted`).

---

## 7. Verification Floor for UI Changes

1. Build cleanly with zero warnings (`make clean && make`, `build/kernel.bin` <= `458,752` B).
2. Run all automated tests (`make test`: all tests pass, including `test_desktop_gui_boot_and_login` and `test_desktop_apps_and_recovery_security`).
3. Visually inspect captured `1024×768` QMP `screendump` PNGs whenever layout, typography, or icon coordinates change to confirm zero clipping, zero overlap, full frame blit before `"desktop: fb ready"`, and `>= 4.5:1` contrast in both Light & Dark themes.
