<p align="center"><img src="logo.png" width="160" alt="Ruby's logo: a red gem with eight facets"></p>
<h1 align="center">Ruby</h1>
<p align="center">Geometry Dash prepares every frame on one CPU core. This Geode mod uses several.<br><b>Up to 3.3 times the frame rate in busy levels, and the same picture.</b></p>

![Amethyst at the same frame, on the left without and on the right with Ruby](docs/images/comparison.jpg)

*Amethyst at the same frame. Particles are random in both.*

For Geometry Dash **2.2081** on Windows or through Proton, with **Geode 5.10.1** or a later version 5. Other versions of the game are not supported.

## How much faster?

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

What to expect:

- **Busy levels gain the most.** With little on screen there is nothing to share out, and Ruby costs about 0.02 ms per frame.
- **CPUs made of several chips gain extra.** The 7950X3D is one. Ruby keeps the game on the chip with the largest cache. With vanilla tied to that chip by hand, the first row is 2.3x and 2.5x.
- **The graphics card can be the limit.** At 2560x1440, an RTX 5080 stops at about 800 fps in the heaviest part of Thinking Space II, whatever the CPU does.
- **Turn vertical sync off** to see any of it.

## Install

There are no downloads yet, so [build it](#build), then copy `build/voduff.ruby.geode` into `geode/mods` in the game's folder.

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

The last row is why there is a limit: every physics step depends on the one before, and OpenGL takes commands from one thread.

### Is it really the same picture?

A test build does the work of a frame twice from the same state, once by Ruby and once by the game, and compares all bytes of the objects, sprites, vertices and the draw order. In seven levels, with restarts and the editor, no byte was different. [CONTRIBUTING.md](CONTRIBUTING.md#check-that-nothing-changes) explains how to run it.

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

## Good to know

- Ruby was written with Claude. Geode doesn't accept mods written by AI on its index, so it can't be published there.
- There is no licence yet, so nobody else may redistribute it.
- Geometry Dash belongs to RobTop Games. This repository has none of its files, apart from the screenshot.

Want to change something? Read [CONTRIBUTING.md](CONTRIBUTING.md) first.
