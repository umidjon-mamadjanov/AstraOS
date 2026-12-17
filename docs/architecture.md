# AstraOS Architecture (Draft)

## Kernel
The initial design is monolithic. Core services such as scheduling, virtual memory, interrupt handling, VFS and device management will execute in kernel space. Kernel subsystems remain separate modules with narrow interfaces.

## Portability
Architecture-dependent code belongs under `kernel/arch/x86_64/`, `kernel/arch/aarch64/` and `kernel/arch/riscv64/`. Shared components belong in architecture-neutral directories such as `kernel/mm/`, `kernel/fs/`, `kernel/scheduler/` and `kernel/ipc/`.

The first implementation targets x86_64. AArch64 and RISC-V are future ports, not currently working targets.

## Everything is a file
A Virtual File System (VFS) will provide a common interface for files, directories and virtual filesystems. Device nodes and process/system information may be exposed through `/dev`, `/proc` and `/sys`. This is an interface principle; it does not mean every resource is stored as a regular disk file.

## GUI and CLI
The graphical environment and command-line tools should use the same documented system APIs. Operations performed in the GUI must have the same effect as equivalent CLI operations. Basic local tasks must work without a network connection.
