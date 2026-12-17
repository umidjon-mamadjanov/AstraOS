# AstraOS

AstraOS is an experimental operating system developed from the ground up.

**Current milestone:** x86_64 Limine boot, serial logging and framebuffer bring-up.

## Principles
- **Offline-first:** local OS functionality must not depend on a network connection.
- **GUI and CLI:** everyday tasks should be possible through a graphical desktop; CLI remains available.
- **Everything is a file through VFS:** regular files, devices, processes and system information can share a unified interface. Not every resource is a disk file.
- **Native application ecosystem:** AstraOS will define its own ABI, SDK, package format and Store.
- **Portable kernel core:** architecture-specific code is isolated from shared subsystems.

## Decisions
| Area | Initial decision |
|---|---|
| Kernel | Monolithic |
| First target | x86_64 |
| Kernel language | C |
| Low-level language | Assembly as needed |
| Boot protocol | Limine |
| Compiler/linker | Clang + LLD |
| Testing | GitHub Actions + QEMU |
| Future targets | AArch64, then RISC-V |

## Build on Ubuntu/Debian
```sh
sudo apt update
sudo apt install -y clang lld make git curl xorriso qemu-system-x86
make iso
make test
```

Run interactively with `make run`. Dependencies are fetched into `build/deps/`; build outputs stay in `build/`.

## Repository map
- `kernel/`: kernel and architecture-specific code
- `boot/`: boot configuration
- `system/`: future init and system services
- `graphics/`: future framebuffer, compositor and window manager
- `userland/`: shell and desktop applications
- `sdk/`: application headers and libraries
- `store/`: Astra Store metadata and schema
- `tools/`: build and test scripts
- `docs/`: architecture decisions

## Astra Store direction
The first Store will use a static, version-controlled catalog and GitHub Releases for package hosting. It will not require a custom always-on server. Installed applications must remain usable offline. Package signatures, hashes, permissions and update verification are required before a public Store launch. See [docs/app-platform.md](docs/app-platform.md).

## Status
This is an early hobby OS project, not a daily-driver operating system. The current kernel only performs boot bring-up. Memory management, interrupts, scheduling, storage, drivers, VFS, GUI, networking and the application platform are future milestones.

## License
AstraOS project files are MIT licensed. Third-party components retain their own licenses.
