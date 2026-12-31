<p align="center"><img src="logo.png" width="160" alt="Ruby's logo: a red gem with eight facets"></p>
<h1 align="center">Ruby</h1>
<p align="center">A Geode mod that spreads Geometry Dash's drawing work over several CPU cores.<br>Busy levels run 2 to 3 times as fast and look the same.</p>
<p align="center"><a href="https://voduff.github.io/ruby/"><b>Website</b></a> · <a href="https://github.com/voduff/ruby/releases/latest"><b>Download</b></a></p>

![Amethyst at the same frame, on the left without and on the right with Ruby](docs/images/comparison.jpg)

*Amethyst at the same frame. Particles are random in both.*

For Geometry Dash on Windows or through Proton. Each version of the game has its own download:

| Geometry Dash | Geode | File |
|---|---|---|
| 2.2091 | 6.1.0 or a later version 6 | `voduff.ruby-2.2091.geode` |
| 2.209 | 5.11.2 | `voduff.ruby-2.209.geode` |
| 2.2081 | 5.10.1 or a later version 5 | `voduff.ruby-2.2081.geode` |

Geode never fully supported 2.209. It runs there in what it calls forward compatibility mode, without its menu in the game, so Ruby's settings can't be changed there.

## Speed

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/benchmark-dark.png">
  <img src="docs/images/benchmark-light.png" alt="Bar chart of the frame rates in the table below, plus Through the Decay, which goes from 3338 to 3146 fps">
</picture>

These were measured with version 1.2.0 or older. Those versions handed finished frames to the system on a thread of their own, which could freeze the picture, so 1.2.1 no longer does. I haven't measured 1.2.1 yet. Expect a bit less than the numbers below.

| Level | Timestep | Whole run | Heaviest 300 frames |
|---|---|---|---|
| Thinking Space II | 1/240 s | 555 to 1807 fps (3.3x) | 354 to 1475 fps (4.2x) |
| Thinking Space II | 1/60 s | 566 to 1445 fps (2.6x) | 367 to 1097 fps (3.0x) |
| Amethyst | 1/240 s | 1158 to 2443 fps (2.1x) | 1018 to 2439 fps (2.4x) |
| Flamewall | 1/240 s | 2214 to 4018 fps (1.8x) | 1877 to 3580 fps (1.9x) |

This and the rest of the measurements are from 2.2081. The newer versions, over the first 5000 frames at 1/240 s, average of three runs each:

| Level | Version | Whole run | Heaviest 300 frames |
|---|---|---|---|
| Thinking Space II | 2.2091 | 853 to 2082 fps (2.4x) | 513 to 1526 fps (3.0x) |
| Amethyst | 2.2091 | 1153 to 2441 fps (2.1x) | 881 to 2117 fps (2.4x) |
| Thinking Space II | 2.209 | 795 to 1624 fps (2.0x) | 390 to 1258 fps (3.2x) |
| Amethyst | 2.209 | 1104 to 1821 fps (1.6x) | 794 to 1653 fps (2.1x) |

Smaller CPUs, on the busiest part of Amethyst (4 or 2 cores of the same 7950X3D, 1/240 s):

| Cores | Vanilla | Ruby |
|---|---|---|
| 4 | 536 fps | 1172 fps (2.2x) |
| 2 (one run only) | 591 fps | 938 fps (1.6x) |

A real 4-core PC also has slower cores, so expect lower numbers on both sides.

Ruby won't help if your graphics card is the slow part. An RTX 5080 at 2560x1440 tops out around 800 fps in the heaviest part of Thinking Space II. It also won't help in empty levels, where it costs about 0.02 ms per frame, or with vertical sync on.

On CPUs with two chips, like the 7950X3D, some of the gain comes from Ruby keeping the game on the chip with more cache. If you pin vanilla to that chip yourself, the first row becomes 2.3x and 2.5x.

## Install

Download the file for your version of the game from the [latest release](https://github.com/voduff/ruby/releases/latest) and put it into `geode/mods` in the game's folder. Take out any older Ruby file first. With the wrong file, Ruby does nothing. You can also [build it](#build) yourself.

| Setting | What it does |
|---|---|
| Enabled | Can be switched at any time, even in a level |
| Extra Threads | 0 picks a number for your CPU, at most 5 |
| Stay On One Chip | For CPUs with several third level caches. Leave it on |

If another mod changes the same functions of the game, Ruby leaves those to the game and says so in Geode's log. It doesn't notice this for every function yet. Mega Hack changes one of those it misses, `applyEnterEffect`, so an option of Mega Hack may not work properly.

## How it works

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/frame-dark.png">
  <img src="docs/images/frame-light.png" alt="Timeline of one frame. Vanilla does everything one after the other in 1.63 ms. With Ruby, five helpers and a swap thread work at the same time, and it takes 0.65 ms.">
</picture>

*Both tied to one chip of the CPU, with a timestep of 1/240 s. The picture shows version 1.2.0. Since 1.2.1 there is no swap thread, and the main thread waits as it does without Ruby.*

| Step of a frame | Vanilla | With Ruby | Source |
|---|---|---|---|
| Find the objects on screen | one core, three passes | several cores, one pass | [SectionCuller](src/core/SectionCuller.hpp) |
| Their colour, opacity and position | one core | several, for most objects | [ObjectPainter](src/core/ObjectPainter.hpp) |
| Order and place all sprites | one core, before drawing | several, while the first are being drawn | [BatchPreparer](src/core/BatchPreparer.hpp) |
| Hand the frame to the system | the game waits | the game waits | |
| Physics, triggers, special objects, OpenGL | one core | one core, the game's own code | |

Physics can't be split because each step needs the result of the one before. OpenGL only takes commands from one thread.

### Checking that it looks the same

A test build runs each frame through Ruby and through the game's own code, then compares every byte of the objects, sprites, vertices and draw order. I ran it on at least seven levels in each version of the game, with restarts and the editor, and found no differences. [CONTRIBUTING.md](CONTRIBUTING.md#check-that-nothing-changes) explains how to run it.

## Build

On Linux, for the Windows version of the game. You need:

- CMake, Ninja, and LLVM with `clang`, `lld-link`, `llvm-lib` and `llvm-rc`
- the [Geode CLI](https://docs.geode-sdk.org/getting-started/geode-cli), version 4 for Geode 6
- the Geode SDK for your version of the game, with its binaries: 5.10.1 for 2.2081, 5.11.2 for 2.209, 6.1.0 for 2.2091
- a checkout of [geode-sdk/bindings](https://github.com/geode-sdk/bindings). `a5dce6f` works for 2.209 and 2.2091, `3e65294` for 2.2081
- [clang-msvc-sdk](https://github.com/geode-sdk/clang-msvc-sdk) and the Windows SDK, unpacked with [xwin](https://github.com/Jake-Shadle/xwin)

```bash
./build.sh --gd 2.2091
```

The result is `build/2.2091/voduff.ruby.geode`. The script looks for these in the places below. Set the variables if yours are elsewhere.

| Variable | Default for 2.2081 | 2.209 | 2.2091 |
|---|---|---|---|
| `GEODE_SDK` | `~/.local/share/geode-sdk` | `~/.local/share/geode-sdk-5.11` | `~/.local/share/geode-sdk-6` |
| `GEODE_BINDINGS_REPO_PATH` | `~/.cache/geode-bindings` | `~/.cache/geode-bindings-new` | `~/.cache/geode-bindings-new` |
| `LLVM_BIN` | `~/.local/opt/llvm21/usr/lib/llvm-21/bin` | same | same |
| `CROSS_TOOLS` | `~/.local/share/Geode/cross-tools`, with `clang-msvc-sdk` and `splat` inside | same | same |

The SDK and the bindings don't work for 2.209 as they are. [prepare-2.209.sh](cmake/prepare-2.209.sh) makes repaired copies of them in `build`.

`./build.sh --install` also copies the mod into the game, if Steam has it in its default folder.

## Notes

- Ruby was written with Claude. Geode doesn't accept mods written by AI on its index, so it can't be published there.
- There is no licence yet, so nobody else may redistribute it.
- Geometry Dash belongs to RobTop Games. This repository has none of its files, apart from the screenshot.

To change something, read [CONTRIBUTING.md](CONTRIBUTING.md).
