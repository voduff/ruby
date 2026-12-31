<p align="center"><img src="logo.png" width="160" alt="Ruby's logo: a red gem with eight facets"></p>
<h1 align="center">Ruby</h1>
<p align="center">A Geode mod that spreads Geometry Dash's drawing work over several CPU cores.<br>Busy levels run 2 to 3 times as fast and look the same.</p>

![Amethyst at the same frame, on the left without and on the right with Ruby](docs/images/comparison.jpg)

*Amethyst at the same frame. Particles are random in both.*

For Geometry Dash **2.2081** on Windows or through Proton, with **Geode 5.10.1** or a later version 5. Other versions of the game are not supported.

## Speed

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/benchmark-dark.png">
  <img src="docs/images/benchmark-light.png" alt="Bar chart of the frame rates in the table below, plus Through the Decay, which goes from 3338 to 3146 fps">
</picture>

| Level | Timestep | Whole run | Heaviest 300 frames |
|---|---|---|---|
| Thinking Space II | 1/240 s | 555 to 1807 fps (3.3x) | 354 to 1475 fps (4.2x) |
| Thinking Space II | 1/60 s | 566 to 1445 fps (2.6x) | 367 to 1097 fps (3.0x) |
| Amethyst | 1/240 s | 1158 to 2443 fps (2.1x) | 1018 to 2439 fps (2.4x) |
| Flamewall | 1/240 s | 2214 to 4018 fps (1.8x) | 1877 to 3580 fps (1.9x) |

Smaller CPUs, on the busiest part of Amethyst (4 or 2 cores of the same 7950X3D, 1/240 s):

| Cores | Vanilla | Ruby |
|---|---|---|
| 4 | 536 fps | 1172 fps (2.2x) |
| 2 (one run only) | 591 fps | 938 fps (1.6x) |

A real 4-core PC also has slower cores, so expect lower numbers on both sides.

Ruby won't help if your graphics card is the slow part. An RTX 5080 at 2560x1440 tops out around 800 fps in the heaviest part of Thinking Space II. It also won't help in empty levels, where it costs about 0.02 ms per frame, or with vertical sync on.

On CPUs with two chips, like the 7950X3D, some of the gain comes from Ruby keeping the game on the chip with more cache. If you pin vanilla to that chip yourself, the first row becomes 2.3x and 2.5x.

## Install

Download `voduff.ruby.geode` from the [latest release](https://github.com/voduff/ruby/releases/latest) and put it into `geode/mods` in the game's folder. You can also [build it](#build) yourself.

| Setting | What it does |
|---|---|
| Enabled | Can be switched at any time, even in a level |
| Extra Threads | 0 picks a number for your CPU, at most 5 |
| Stay On One Chip | For CPUs with several third level caches. Leave it on |

If another mod changes the same functions of the game, Ruby leaves those to the game and says so in Geode's log.

## How it works

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/frame-dark.png">
  <img src="docs/images/frame-light.png" alt="Timeline of one frame. Vanilla does everything one after the other in 1.63 ms. With Ruby, five helpers and a swap thread work at the same time, and it takes 0.65 ms.">
</picture>

*Both tied to one chip of the CPU, with a timestep of 1/240 s.*

| Step of a frame | Vanilla | With Ruby | Source |
|---|---|---|---|
| Find the objects on screen | one core, three passes | several cores, one pass | [SectionCuller](src/core/SectionCuller.hpp) |
| Their colour, opacity and position | one core | several, for most objects | [ObjectPainter](src/core/ObjectPainter.hpp) |
| Order and place all sprites | one core, before drawing | several, while the first are being drawn | [BatchPreparer](src/core/BatchPreparer.hpp) |
| Hand the frame to the system | the game waits | another thread waits, unless vertical sync is on | [SwapThread](src/core/SwapThread.hpp) |
| Physics, triggers, special objects, OpenGL | one core | one core, the game's own code | |

Physics can't be split because each step needs the result of the one before. OpenGL only takes commands from one thread.

### Checking that it looks the same

A test build runs each frame through Ruby and through the game's own code, then compares every byte of the objects, sprites, vertices and draw order. I ran it on seven levels, with restarts and the editor, and found no differences. [CONTRIBUTING.md](CONTRIBUTING.md#check-that-nothing-changes) explains how to run it.

## Build

On Linux, for the Windows version of the game. You need:

- CMake, Ninja, and LLVM with `clang`, `lld-link` and `llvm-rc`
- the [Geode CLI](https://docs.geode-sdk.org/getting-started/geode-cli) and Geode SDK 5.10.1
- a checkout of [geode-sdk/bindings](https://github.com/geode-sdk/bindings) that has 2.2081
- [clang-msvc-sdk](https://github.com/geode-sdk/clang-msvc-sdk) and the Windows SDK, unpacked with [xwin](https://github.com/Jake-Shadle/xwin)

```bash
./build.sh
```

The script looks for these in the places below. Set the variables if yours are elsewhere.

| Variable | Default |
|---|---|
| `GEODE_SDK` | `~/.local/share/geode-sdk` |
| `GEODE_BINDINGS_REPO_PATH` | `~/.cache/geode-bindings` |
| `LLVM_BIN` | `~/.local/opt/llvm21/usr/lib/llvm-21/bin` |
| `CROSS_TOOLS` | `~/.local/share/Geode/cross-tools`, with `clang-msvc-sdk` and `splat` inside |

`./build.sh --install` also copies the mod into the game, if Steam has it in its default folder.

## Notes

- Ruby was written with Claude. Geode doesn't accept mods written by AI on its index, so it can't be published there.
- There is no licence yet, so nobody else may redistribute it.
- Geometry Dash belongs to RobTop Games. This repository has none of its files, apart from the screenshot.

To change something, read [CONTRIBUTING.md](CONTRIBUTING.md).
