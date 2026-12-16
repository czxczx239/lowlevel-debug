# lowlevel-debug

![language](https://img.shields.io/badge/language-C-blue) ![license](https://img.shields.io/badge/license-MIT-green)

A low level debugging helper for Windows

## What it does

lowlevel-debug exposes the processor state that the Win32 debugging
API keeps to itself: the debug registers DR0 to DR7 of the current
thread, the general register set of a thread in another process, and a
reader for physical memory built on the `\\.\PhysicalMemory` section.

Reading the control registers and the physical memory needs
administrator rights and `SeDebugPrivilege`.

## Building

The project builds with the LLVM toolchain and the Windows SDK:

```bat
build.bat
```

The result is `build\lowlevel-debug.exe`.

## Usage

```
lowlevel-debug regs
lowlevel-debug context <pid>
lowlevel-debug phys <address> [length]
```

## Examples

```
lowlevel-debug regs
lowlevel-debug context 1234
```

## Requirements

- Windows 10 or newer
- LLVM with `clang-cl.exe` and `lld-link.exe`
- The Windows 10 SDK
- Administrator rights for the commands that touch disks, physical
  memory or the registry

## License

MIT. See [LICENSE](LICENSE).
