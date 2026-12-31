# Ruby

A Geode mod for Geometry Dash **2.2081** (Windows, also through Proton) that prepares a level's sprites on several CPU cores. Needs Geode 5.10.1 or a later version 5.

## What it changes

| Step of a frame | Vanilla | With Ruby |
|---|---|---|
| Finding the objects on screen | one core, three passes | several cores, one pass (`src/core/SectionCuller.hpp`) |
| Colours, opacity and position of these objects | one core | several, for the 90% and more without special behaviour (`src/core/ObjectPainter.hpp`) |
| Draw order and corner positions of all sprites | one core, before drawing | several, while the first ones are already being drawn (`src/core/BatchPreparer.hpp`) |
| Handing the finished frame to the system | the game waits | another thread waits, unless vertical sync is on (`src/core/SwapThread.hpp`) |
| Physics, triggers, objects with special behaviour, OpenGL calls | one core | one core, the game's own code |

On CPUs with several third level caches (most Ryzen 9), all of this stays on the chip with the largest one (`src/core/CacheGroup.hpp`). Without that, the threads lose most of what they gain.

The last row is why the gain has a limit: every physics step depends on the one before, and OpenGL takes commands from one thread. And once the CPU is fast enough, the graphics card is the limit.

`src/EngineCheck.cpp` makes sure that the functions involved are the expected ones and that no other mod has hooked them. It contains addresses for 2.2081, so another game version needs new ones.

## Build (Linux)

```bash
./build.sh
```

makes `build/voduff.ruby.geode`. `./build.sh --install` also copies it into the game.

## Tests

- `./build.sh --verify` makes a slow version that does the work of a frame twice from the same state, once by Ruby and once by the game, and compares all bytes of all objects, sprites, vertices and the draw order. Culling is compared in every eighth frame, as that is slow. The results are in Geode's log.
- `./build.sh --timing` makes a version that logs how long each step takes.
- `./build.sh --bench` makes a second mod that plays a level file at a fixed timestep and measures each step. `bench/src/main.cpp` lists its environment variables. It does nothing without them, but doesn't belong in a normal installation.

Runs differ by 10% and more, so compare several, alternating with and without Ruby.

## Measured

Ryzen 9 7950X3D, RTX 5080, Proton, 1920x1080, no frame limit, median of three alternating runs each. The heaviest part is the 300 frames that take vanilla the longest.

| Level | Timestep | Whole run | Heaviest part |
|---|---|---|---|
| Thinking Space II | 1/240 s | 555 to 1807 fps (3.3x) | 354 to 1475 fps (4.2x) |
| Thinking Space II | 1/60 s | 566 to 1445 fps (2.6x) | 367 to 1097 fps (3.0x) |
| Amethyst | 1/240 s | 1158 to 2443 fps (2.1x) | 1018 to 2439 fps (2.4x) |
| Flamewall | 1/240 s | 2214 to 4018 fps (1.8x) | 1877 to 3580 fps (1.9x) |

A good part of this comes from staying on one of the CPU's two chips. With vanilla tied to one chip by hand as well, the first row is 2.3x and 2.5x.

At 2560x1440, the graphics card takes 1.26 ms for the heaviest part of Thinking Space II, so it doesn't get faster than about 800 fps there, whatever the CPU does.
