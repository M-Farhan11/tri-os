# Usage guide

How to install, start, test and change TriOS. Start here if you are new.

## 1. Install (Windows, once)
The full list of programs is in [requirements.txt](../requirements.txt).

1. Install [Git](https://git-scm.com) and [MSYS2](https://www.msys2.org). Keep the
   default MSYS2 folder, `C:\msys64`.
2. Accept the GitHub invitation to the repository, or you will not be able to push.
3. In PowerShell:
   ```powershell
   git clone https://github.com/M-Farhan11/tri-os.git
   cd tri-os
   powershell -ExecutionPolicy Bypass -File scripts/setup.ps1
   ```

On Ubuntu or WSL, use the `apt` line in `requirements.txt` instead of the script.

## 2. Start it
Open **MSYS2 UCRT64** from the Start menu, not PowerShell, then:

```bash
cd "/c/path/to/tri-os"    # C:\ becomes /c/, D:\ becomes /d/
make run
```

A QEMU window opens with the `trios>` prompt. Click in it to type.
`Ctrl+Alt+G` releases the mouse. `halt` powers it off.

| Command | Effect |
|---|---|
| `make` | Build only |
| `make run` | Build if needed, then start |
| `make test` | Run the 21 automated tests |
| `make debug` | Start paused, waiting for GDB on port 1234 |
| `make clean` | Delete build output |

## 3. What happens when it starts
1. The BIOS loads `boot/stage1.asm` (512 bytes), which loads stage 2.
2. `boot/stage2.asm` shows the logo and progress bar, reads the memory map, enables A20, loads the kernel and
   switches the CPU to 32-bit protected mode.
3. `kernel/arch/entry.asm` sets up the stack and calls `kernel_main`.
4. `kernel/kernel.cpp` starts the drivers, interrupts, heap, file system and scheduler.
5. `kernel/shell/shell.cpp` shows the prompt and runs commands.

More detail: [architecture.md](architecture.md) and [design.md](design.md).

## 4. Check that everything works
Type these in the QEMU window, in order.

| # | Type | Expected |
|---|---|---|
| 1 | *(just boot)* | The logo and a bar that reaches 100%, then `TriOS` and its version, `Boot OK`, then `trios>` |
| 2 | `help` | Five groups: System, Assembly, Memory, Files, Tasks |
| 3 | `echo Hello COAL` | `Hello COAL` |
| 4 | Up and Down arrows | Earlier commands come back |
| 5 | `color yellow blue`, `clear` | Blue screen, yellow text. Undo: `color lightgray black`, `clear` |
| 6 | `calc 12 * 5` | `60 (0x0000003c)` |
| 7 | `calc 5 / 0` | `Error: division by zero`, no crash |
| 8 | `calc 2147483647 + 1` | `Error: the result does not fit in 32 bits` |
| 9 | `regs` | Registers, with `cs=0008` and `IF=1` |
| 10 | `memtest` | Six `ok` lines, then `Memory test passed` |
| 11 | `hexdump 0x7dfe 2` | `55 aa`, the boot signature |
| 12 | `write a.txt hello`, `append a.txt world`, `cat a.txt` | Two lines: `hello`, `world` |
| 13 | `rm a.txt`, `cat a.txt` | `a.txt: file not found` |
| 14 | `uptime`, twice | The time goes up |
| 15 | `abc` | `Unknown command: abc (type 'help')` |
| 16 | `start clock`, `start counter` | A clock and a running number at the top right |
| 17 | `echo hi`, then `ps` twice | The shell still answers; the counter's ticks go up |
| 18 | `kill 2`, `kill 0` | `Task 2 stopped`, then `The shell cannot be stopped` |
| 19 | `reboot`, then `ls` | Boots again; only `welcome.txt` is left |
| 20 | `crash` | Red panic screen, `Divide error`. It stays frozen on purpose: close the window |
| 21 | `make run` again, then `halt` | The window closes |

`make test` checks most of this automatically and should end with all tests passed.

## 5. Make a change
```bash
git switch main
git pull
git switch -c feat/my-change
# edit, then run: make test
git add -A
git commit -m "Describe the change"
git push -u origin feat/my-change
```
Open a pull request on GitHub and merge it once CI is green. Run Git in PowerShell
or Git Bash: the MSYS2 terminal may not find it.

**Adding a shell command:** write a handler in a `kernel/shell/commands_*.cpp` file
and add a row to the table at the bottom of that file. `help` lists it automatically.

Ideas for further work are in [team.md](team.md).

## 6. Common problems
| Problem | Fix |
|---|---|
| `make: command not found` | You are not in the MSYS2 UCRT64 terminal |
| `nasm` or `clang++` not found | Same as above, or run `scripts/setup.ps1` again |
| `MSYS2 not found` from the setup script | MSYS2 is not in `C:\msys64` |
| `cd` fails | Put quotes around a path with spaces |
| `Permission denied` when pushing | Accept the GitHub invitation first |
| The screen flickers and restarts in a loop | A triple fault, usually from new Assembly code. Undo the last change and retry in smaller steps |
