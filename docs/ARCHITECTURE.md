# Architecture

## Layout

| Path | Contents |
|---|---|
| `core/` | Portable C runtime |
| `cli/` | Headless runner used for testing |
| `android/` | Java app, JNI glue and resources |
| `scripts/` | APK build script |

## Core modules

| File | Role |
|---|---|
| `cpu.c`, `exec.h` | Interpreter and shared instruction semantics |
| `run.c`, `block.h` | ARM64 recompiler and dispatch |
| `bus.c`, `hw.c` | Memory map, timers, interrupts, DMA |
| `gte.c`, `gpu.c`, `mdec.c`, `spu.c` | Geometry, graphics, video, sound |
| `cd.c`, `iso.c`, `exe.c` | Disc access and boot |
| `kernel.c` | BIOS calls in C |
| `emulator.c` | Public interface for frontends |

## Recompilation

`run.c` translates each basic block the first time it runs and caches it in executable memory. Before reuse, the block is compared with the bytes in RAM, so overlays and self-modifying code are translated again. Simple integer instructions are emitted as ARM64; everything else calls the shared routines in `exec.h`. BIOS entry points use the interpreter.

## Android

One thread runs a frame, copies the picture to a bitmap and writes audio. The blocking audio write paces the game. The core keeps global state, so only one instance can run.
