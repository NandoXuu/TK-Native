# TK-Native: Project — RTC Edition

Same project as the [main edition](https://github.com/NandoXuu/TK-Native), plus a real-time corruptor. It installs as a separate app.

A static recompilation experiment that runs **Tekken (PS1, SLUS-00006)** natively on Android ARM64. Written from scratch in C, with a small Java app on top.

> [!IMPORTANT]
> **No game data is included.** You need a `.bin` + `.cue` dump of a disc you own.

<p>
<img src="docs/screenshots/1.png" width="400" height="300" alt="Screenshot 1">
<img src="docs/screenshots/2.png" width="400" height="300" alt="Screenshot 2">
<img src="docs/screenshots/3.png" width="400" height="300" alt="Screenshot 3">
<img src="docs/screenshots/4.png" width="400" height="300" alt="Screenshot 4">
</p>

*Frames captured with the headless runner.*

## Features

- On-device recompiler: translates your game's MIPS code to ARM64 while it runs
- GTE, software GPU, MDEC video, SPU, CD-ROM and CD audio
- BIOS calls replaced in C, so no BIOS file is needed
- Touch controls (stick or D-pad), gamepad support and pause menu
- Nearest or smooth video filter and an on-screen speed counter

## RTC corruptor

Tap **RTC** in game to corrupt graphics, sound, game memory or 3D math in real time, with adjustable intensity, auto mode and seed replay. Only emulated memory changes; your disc image is never modified. Corrupting game memory may freeze the game: use **Reset game** or restart the app.

## How it works

Download the APK, pick your own dump and play. The app reads the game code from **your** disc and translates it to native ARM64 in memory. The APK contains no game code, and nothing translated is saved to storage.

Most simple arithmetic and logic instructions become ARM64 instructions. Loads, stores, branches, GTE and the rest call C routines.

## Build on Termux

```sh
pkg install git clang make python openjdk-21 aapt d8 apksigner zip
git clone https://github.com/NandoXuu/TK-Native && cd TK-Native
./scripts/build-apk.sh
```

The script needs an `android.jar` (`ANDROID_JAR`, default `$PREFIX/share/java/android.jar`) and links resources against `/system/framework/framework-res.apk` (`RESOURCE_JAR`).

### Headless runner

```sh
make
./build/tknative-cli game.bin -a -f 3000
```

## Play

Install the APK, tap **Select files** and pick both the `.bin` and the `.cue`. On Android 11+ you can instead put them in `Download/TK-Native/` (same base name), tap **Load from Download/TK-Native** and allow file access. Press Back to pause.

## How it was built

1. Analyzed the executable and wrote an R3000 interpreter.
2. Added the console hardware until the game booted and fought.
3. Wrapped the core in an Android app.
4. Built a first static recompiler from recorded blocks.
5. Replaced it with the on-device recompiler, so no game code has to be shipped.

In a headless test on the author's phone: 164% of full speed with the old static build, 220% with the on-device recompiler.

Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)

## Test device

| | |
|---|---|
| Phone | Xiaomi Redmi 13C 5G (23124RN87G) |
| SoC | MediaTek MT6835, 8 cores (2+6) up to 2.20 GHz |
| GPU | Mali-G57 MC2 |
| RAM | 8 GB |
| Display | 720x1600, 60 Hz |
| System | Android 15, aarch64 |

Core-only speed measured in Termux (no Android video or audio), 3000 frames:

| Build | Speed |
|---|---|
| Main | 232–236% |
| RTC Edition, idle | 182–237% |
| RTC Edition, corrupting graphics, sound and 3D | 180–221% |

Results vary a lot between runs on this phone, so small differences are not meaningful.

## Warnings and known limits

- **Never publish** disc images or executables.
- No memory card, so progress is not saved.
- No SPU reverb, noise or pitch modulation.
- Timing and GTE precision are approximate.
- **Performance is lower on some devices (tested).** Speed depends on your phone. If the system blocks executable memory, the app falls back to the slow interpreter.
- Only arm64-v8a, Android 8.0+. Other discs or regions are untested.

## Legal

Unofficial fan project, not affiliated with or endorsed by Bandai Namco or Sony. Tekken and PlayStation are trademarks of their owners. Screenshots show their copyrighted content and are not covered by the license.

## Credits

- [NandoXuu](https://github.com/NandoXuu): author
- Claude (Anthropic): AI collaborator

Code released under the [MIT License](LICENSE).
