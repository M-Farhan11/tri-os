# TriOS Bootloader Plan & Implementation Notes

## 1. Architecture & Constraints
- **Boot Mode:** Legacy 16-bit BIOS (`INT 13h` LBA extended read, `INT 10h` video, `INT 15h` E820 & microsecond wait).
- **Stage 1 (`boot/stage1.asm`):** Fixed `512` bytes at `0x7C00`, `0xAA55` boot signature. Loads 8 sectors (LBA `1..8`) to `0x7E00` and jumps with `DL = boot_drive`. Unchanged to preserve boot stability.
- **Stage 2 (`boot/stage2.asm`):** Fixed `4,096` bytes (8 sectors at `0x7E00`; `985` bytes used, `3,111` bytes free). Loads kernel from LBA `9` in `32 KB` chunks (`CHUNK_SECTORS = 64`) to `0x10000`, switches to 32-bit protected mode (`CODE_SEL = 0x08`, `DATA_SEL = 0x10`), copies kernel to `0x100000`, and jumps to `_start`.

## 2. Visual & UX Design (Implemented)
- **Splash Screen:** `show_logo` sets `80×25` text mode (`AX = 0x0003`), hides the hardware cursor (`AH = 0x01, CX = 0x2607`), tints the banner rows light cyan (`0x0B`), and displays the ASCII `TriOS` logo plus `"TriOS stage 2  |  x86 Protected-Mode Bootloader"`.
- **Progress Indicator:** `show_progress` updates a 20-cell progress bar (`5%` per `#` cell, `50 ms` per step via `INT 15h AH = 0x86`, ~1 s total) only after real checkpoints complete:
  - `25%` — `Memory map read` (`detect_memory`, BIOS E820)
  - `50%` — `A20 line enabled` (`enable_a20`, BIOS `INT 15h 2401h` + fast A20 port `0x92`)
  - `90%` — `Kernel loaded` (`load_kernel`, LBA disk read)
  - `100%` — `Entering 32-bit mode` (restores cursor `CX = 0x0607` before `CR0.PE = 1`)
- **Error Handling:** `fatal16` restores the cursor, tints error rows bright red (`0x0C`), prints the exact failure (`no BIOS memory map`, `cannot enable A20`, `cannot read kernel`) to VGA and `COM1`, and halts cleanly.

## 3. Reliability Improvements Applied
- Clamped `bar_target` to `BAR_CELLS` (`20`) to prevent buffer overrun on `bar_cells`.
- Updated `a20_is_on` to save and restore original bytes at `0x0500` and `0xFFFF:0x0510` while preserving `ZF`.
- Added bounded `COM1` LSR (`0x3FD` bit 5) transmitter-ready polling in `print16`.
