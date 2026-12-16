# Vision

## Goal
Show what happens between power-on and a command prompt, with code small enough
that one student can read and explain all of it.

## Why a kernel
A kernel needs the COAL syllabus for real: registers, the stack, calling
conventions, addressing, segmentation, interrupts and port I/O.

## Principles
1. **Assembly where it matters.** Anything C++ cannot express, plus a toolkit of
   routines that demonstrates the syllabus directly.
2. **Readable over clever.** Simple algorithms, with comments that explain why.
3. **Modular.** Each module can be replaced without rewriting its neighbours.
4. **Tested.** Every command is checked by booting the real image.

## Out of scope
GUI, networking, user mode, paging, multitasking, persistent storage and real
hardware support. Some of these are good extensions; see the [roadmap](roadmap.md).
