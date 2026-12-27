# Architecture

## Layout

| Path | Contents |
|---|---|
| `core/` | Portable C runtime |
| `cli/` | Headless runner used for testing and recording |
| `android/` | Java app, JNI glue and resources |
| `tools/` | Recompiler (`generate.py`) |
| `scripts/` | APK build script |

## Core modules

| File | Role |
|---|---|
| `cpu.c`, `exec.h` | Interpreter and shared instruction semantics |
| `run.c`, `record.c`, `block.h` | Block dispatch and recording |
| `bus.c`, `hw.c` | Memory map, timers, interrupts, DMA |
| `gte.c`, `gpu.c`, `mdec.c`, `spu.c` | Geometry, graphics, video, sound |
| `cd.c`, `iso.c`, `exe.c` | Disc access and boot |
| `kernel.c` | BIOS calls in C |
| `emulator.c` | Public interface for frontends |

## Recompilation

The recorder stores each straight-line block the game executes. `generate.py` turns every block into a C function. At run time a compiled block is used only if the bytes in RAM still match the recorded ones; otherwise the interpreter runs. This keeps overlays and self-modifying code correct.

## Android

One thread runs a frame, copies the picture to a bitmap and writes audio. The blocking audio write paces the game. The core keeps global state, so only one instance can run.
