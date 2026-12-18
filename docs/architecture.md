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

## Memory management (current prototype)

The x86_64 prototype includes a bitmap-based physical memory manager (PMM) for usable
physical pages below 4 GiB and a four-level virtual memory manager (VMM) that attaches
to the page tables supplied by Limine. The VMM currently maps and unmaps 4 KiB pages,
uses the HHDM to access page-table frames, rejects unsupported large-page paths, and
invalidates individual translations with `invlpg`.

A separate 1 GiB virtual-region arena begins at `0x0000500000000000`. Its bitmap
allocator reserves contiguous 4 KiB virtual-page ranges and supports release and
first-fit reuse. The lower-level region API only reserves virtual addresses.
The integrated `vmm_alloc()` API reserves a region, allocates physical pages,
maps them, and records ownership. `vmm_free()` verifies the complete allocation,
unmaps its pages, releases the physical pages, and then releases the virtual region.
Raw region release rejects ranges currently owned by the integrated allocator.

These allocators are an early single-CPU prototype. They do not yet provide locking,
SMP safety, demand paging, page-table reclamation, or robust recovery from allocator
metadata corruption. The 4 GiB PMM limit and fixed virtual-region arena are temporary
design constraints.

## Kernel heap (current prototype)

The kernel heap is backed by the VMM's owned virtual allocations. It currently
provides 16-byte-aligned `kmalloc()`, zero-initializing `kcalloc()`,
data-preserving `krealloc()`, and checked `kfree()`. The allocator uses
boundary metadata, a first-fit free list, block splitting, and adjacent-block
coalescing. A fully free extent is returned to the VMM and PMM.

The heap is a single-CPU prototype with no locking or SMP/interrupt-context
safety. It does not yet provide aligned-allocation APIs, per-size caches, or
guard pages. Invalid and repeated frees are rejected when the pointer can be
validated against a known heap extent.
