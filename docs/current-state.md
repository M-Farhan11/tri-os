# Current state

**Version:** pre-release

## Works
- Repository and documentation
- Build system, automated QEMU tests and GitHub Actions CI
- Bootloader: memory map, A20, kernel loading, protected mode

## Not built yet
- Everything in milestones 2-8 of the [roadmap](roadmap.md)

## Known limits
- The kernel binary may be at most 448 KB (the loader's temporary area)
