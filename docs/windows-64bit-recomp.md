# Native Windows 11 64-bit Recomp Investigation

Investigation for [DCotE-Recomp #81](https://github.com/coreydwillis/DCotE-Recomp/issues/81).

## Summary & Recommendation

**Yes, a native Windows x64 recomp build makes sense as a long-term preservation goal, not an urgent replacement.**

- Today on Windows 11 x64, the patched 32-bit `CoCMainWin32.exe` (via `DCotE-Launcher` and `CoCHD.asi`) still runs reliably through WoW64 and keeps full compatibility with existing ASI mods and patches.
- A native Windows x64 `DCotE-Recomp` build becomes valuable if Microsoft ever removes 32-bit x86 WoW64 support, or for Windows on ARM64 users where native/emulated x64 tooling is preferred.
- **Recommendation:** Keep Windows on the patched 32-bit EXE for now, and treat a Windows x64 recomp target as an optional future build sharing the Linux backend (`SDL3` + `Vulkan/DXVK`), gated behind a clear proof-of-concept before adding it to `DCotE-Launcher`.

## Does a 64-bit build allow more than 4 GB of RAM?

**Partially: yes for host-side resources, no for guest game memory.**

In `Recomp-Framework/win32/runtime/cpu32.h` and `rt32.c`:

- The runtime reserves a fixed **4 GiB virtual address window** at `GUEST_BASE` (`0x10000000000ull`, 1 TiB) using `mmap(..., 1ull << 32, PROT_NONE, ...)`.
- Guest pointers are strictly 32-bit offsets converted via:
  - `G2H(a)` = `(void *)(uintptr_t)(GUEST_BASE + (uint32_t)(a))`
  - `H2G(p)` = `(uint32_t)((uintptr_t)(p) - GUEST_BASE)`

Because the recompiled game code itself retains 32-bit pointers, structs, and heap addresses:

- **Guest memory (game heap, level objects, scripts, AI):** remains capped at the 4 GiB address window (in practice, similar to a Large Address Aware 32-bit process). Lifting this cap would require full source decompilation to native 64-bit structs, not just static recompilation.
- **Host memory (outside `GUEST_BASE`):** can exceed 4 GB freely in a 64-bit host process. That benefits high-resolution texture caches, shader/pipeline caches, audio decode buffers, video decoding (FFmpeg), and modern graphics backends (Vulkan/DXVK, Metal, D3D11/D3D12).

## Audit of `Recomp-Framework/win32/` for Windows x64

The Linux backend (`Recomp-Framework/win32/linux/`) is much closer to a Windows x64 port than the macOS backend (`cocoa32.m` / `d3d9_metal.m`).

| Area | Current Implementation | Windows x64 Port Work |
|------|------------------------|-----------------------|
| **Guest Memory** | `mmap` / `mprotect` (`rt32.c`) | Replace with `VirtualAlloc(MEM_RESERVE, PAGE_NOACCESS)` for the 4 GiB window, `VirtualAlloc(MEM_COMMIT)` for fresh pages, `VirtualFree(MEM_DECOMMIT)` / `MEM_RELEASE` on `gvm_free`, and `VirtualProtect` for protection changes |
| **Exception Handling** | POSIX signals (`sigaction`) | Replace with `AddVectoredExceptionHandler` |
| **Threads / Sync / Dynamic Loading** | `pthread`, `dlopen` (`-ldl -lpthread`) | Use MinGW-w64 `winpthreads` or native Win32 threads + `LoadLibrary` / `GetProcAddress` |
| **Window & Input** | `linux/host_sdl.c` (SDL3) | Partially reusable, but relies on POSIX/Apple compatibility helpers (`pthread`, `clock_gettime_nsec_np`) and POSIX timing APIs in the D3D9 path; needs a Windows compat layer or native replacements |
| **Audio** | `linux/audio_sdl.c` (SDL3) | Reusable with a Windows SDL3 build and any needed threading/timing shims |
| **Graphics (D3D9)** | `linux/d3d9_linux.h` + `dxvk.mk` (DXVK on Vulkan) | Either DXVK-native/Vulkan on Windows, or a host D3D9/D3D11 wrapper; `d3d9_bridge.cpp` also needs `.dll` loading paths instead of hard-coded `.so`/`.dylib` paths |
| **Media / Conversion** | FFmpeg (`ffmpeg.mk`), Capstone (`capstone.mk`), LLVM (`llvm.mk`) | Build or bundle Windows x64 binaries (MSYS2/Clang targeting `x86_64-w64-mingw32`) |
| **Game Mods & Plugins** | `CoC-Recomp/*.c` (no `.asi` loader) | Existing 32-bit `.asi` plugins (`CoCHD.asi`) cannot run directly inside a 64-bit recomp; features must live in `CoC-Recomp/` |
| **Symbol Exports** | `-rdynamic` (ELF) | Needs explicit `.def` / `__declspec(dllexport)` import library so converted game code can resolve runtime symbols on Windows |

## Trade-offs vs. Patched 32-bit `CoCMainWin32.exe`

| Factor | Patched 32-bit EXE (`CoCHD.asi`) | Native Windows x64 Recomp |
|--------|----------------------------------|---------------------------|
| **Windows 11 x64 today** | Works natively via WoW64 | Works natively |
| **If 32-bit x86 WoW64 is removed** | Stops working | Continues working |
| **Windows on ARM64** | Requires x86 emulation | Runs under x64 emulation unless a separate native ARM64 build, toolchain, and packaging target is added |
| **Host RAM >4 GB (caches/textures/GPU)** | Limited to 32-bit address space | Unrestricted |
| **Guest heap >4 GB** | No (32-bit pointers) | No (32-bit guest window at `GUEST_BASE`) |
| **Existing `.asi` mod compatibility** | Full | None (features ported to `CoC-Recomp/`) |
| **First-start build requirement** | None (patches in place) | Requires bundled Clang/LLVM converter toolchain |

## Suggested Next Steps (if pursued later)

1. Split host-specific seams before compiling on Windows (`rt32.c` includes `mach-o/dyld.h` and calls `_NSGetExecutablePath` and `rt_cocoa_run`; `d3d9_bridge.cpp` uses POSIX loader/file APIs and hard-coded `.so`/`.dylib` paths).
2. Prototype compiling `Recomp-Framework/win32/` with `clang` targeting `x86_64-w64-mingw32` against a minimal test PE32 (matching `.github/workflows/linux.yml`'s `run` test).
3. Add a `win32_host` compatibility shim covering `VirtualAlloc` (`MEM_RESERVE`/`MEM_COMMIT`), `VirtualFree` (`MEM_DECOMMIT`/`MEM_RELEASE`), `VirtualProtect`, `AddVectoredExceptionHandler`, timing/threading shims, and `.def`/export symbols.
4. Port `host_sdl.c` and `audio_sdl.c` onto that shim with Windows SDL3, then evaluate DXVK/Vulkan vs. native D3D9 for `d3d9_bridge.cpp`.
5. Only add an optional Windows x64 target to `DCotE-Launcher` once the proof-of-concept runs cleanly and matches Linux/macOS feature parity.
