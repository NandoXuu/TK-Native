# TK-Native: Project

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

- MIPS R3000 interpreter and MIPS-to-C block recompiler
- GTE, software GPU, MDEC video, SPU, CD-ROM and CD audio
- BIOS calls replaced in C, so no BIOS file is needed
- Touch controls (stick or D-pad), gamepad support and pause menu
- Nearest or smooth video filter and an on-screen speed counter

## Two kinds of build

| | Release APK | Personal build |
|---|---|---|
| How the game runs | Interpreter | Recorded blocks run as native code |
| Speed | **Slow** | Smooth on the author's phone |
| Contains game code | No | **Yes** |
| Can be shared | Yes | **Never** |

The APK on the Releases page is the interpreter build. For good speed, build your own.

## Build on Termux

```sh
pkg install git clang make python openjdk-21 aapt d8 apksigner zip
git clone https://github.com/NandoXuu/TK-Native && cd TK-Native
./scripts/build-apk.sh
```

The script needs an `android.jar` (`ANDROID_JAR`, default `$PREFIX/share/java/android.jar`) and links resources against `/system/framework/framework-res.apk` (`RESOURCE_JAR`).

### Personal build

```sh
make
./build/tknative-cli game.bin -a -f 20000 -r build/blocks.bin   # 1. record
python3 tools/generate.py build/blocks.bin                      # 2. translate to C
./scripts/build-apk.sh --recomp                                 # 3. compile with -O3 and LTO
```

Both steps 1 and 3 take several minutes. `game.cue` must sit next to `game.bin`. `-a` presses buttons automatically; code it never reaches stays in the interpreter.

## Play

Install the APK, tap **Select files** and pick both the `.bin` and the `.cue`. On Android 11+ you can instead put them in `Download/TK-Native/` (same base name), tap **Load from Download/TK-Native** and allow file access. Press Back to pause.

## How it was built

1. Analyzed the executable and wrote an R3000 interpreter.
2. Added the console hardware until the game booted and fought.
3. Recorded executed blocks and translated them to C.
4. Wrapped the core in an Android app.
5. Tuned compiler flags (`-O3`, LTO). In a headless test this went from 128% to 164% of full speed. Profile-guided optimization did not help.

Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)

## Warnings and known limits

- **Never publish** `build/`, a `--recomp` APK, disc images or executables.
- No memory card, so progress is not saved.
- No SPU reverb, noise or pitch modulation.
- Timing and GTE precision are approximate.
- Recorded coverage is small (intro and one fight), so other content may be slower.
- Only arm64-v8a, Android 8.0+. Other discs or regions are untested.

## Legal

Unofficial fan project, not affiliated with or endorsed by Bandai Namco or Sony. Tekken and PlayStation are trademarks of their owners. Screenshots show their copyrighted content and are not covered by the license.

## Credits

- [NandoXuu](https://github.com/NandoXuu): autor (Project initiation, construction of the main architecture,
- Interpreter construction. 
- Claude (Anthropic): AI collaborator and Assistant

Code released under the [MIT License](LICENSE).




