# FOS — Educational Operating System

This repository contains an operating systems course project based on an existing educational kernel. It is an opportunity to study how operating system concepts work at the implementation level rather than only in theory.

## Main areas

- Memory management, paging and working sets.
- Kernel heap and shared memory.
- Process management and user environments.
- CPU scheduling, synchronization and system calls.

## Source structure

- [kern/mem/](kern/mem/): kernel memory management.
- [kern/proc/](kern/proc/): processes and user environments.
- [kern/cpu/](kern/cpu/): CPU-related kernel code.
- [kern/tests/](kern/tests/): kernel tests.
- [user/](user/): user-space programs.

## Build environment

The project Makefile expects an i386-elf cross-compiler and supports QEMU and GDB. Bochs configuration files are also included.

```bash
make
make qemu
```

See [GNUmakefile](GNUmakefile) for the available build targets.

## Attribution

This is a course project built on existing operating system code, not a kernel written entirely from scratch. The original copyright and attribution notices are available in [kern/COPYRIGHT](kern/COPYRIGHT).
