# Roadmap

| # | Milestone | Branch | Done |
|---|---|---|---|
| 0 | Repository and documentation | `main` | Yes |
| 1 | Toolchain, CI, bootloader to protected mode | `feat/toolchain-boot` | Yes |
| 2 | C++ kernel printing to VGA and serial | `feat/kernel-core` | Yes |
| 3 | Interrupts, keyboard, timer, panic screen | `feat/interrupts-drivers` | Yes |
| 4 | Shell and basic commands | `feat/shell` | Yes |
| 5 | Assembly toolkit | `feat/asm-toolkit` | Yes |
| 6 | Memory manager | `feat/memory-manager` | Yes |
| 7 | RAM file system | `feat/ramfs` | Yes |
| 8 | Final documentation, `v1.0.0` | `docs/final-polish` | Yes |

## Next
| Work | Owner | Branch | Done |
|---|---|---|---|
| Boot logo and progress bar | Hamza | `feat/boot-logo` | |
| Multitasking, `ps` and `kill` | Hamza | `feat/multitasking` | |

Details are in [team.md](team.md).

- Viva preparation document (.docx)

## Ideas after v1.0.0
- Paging
- Saving files to the disk image
- Shell pipes, tab completion or a small text editor
- A number-base converter or bit-manipulation commands in Assembly
