# Ruby

A Geode mod for Geometry Dash **2.2081** (Windows, also through Proton) that prepares a level's sprites on several CPU cores. Needs Geode 5.10.1 or a later version 5.

## What runs in parallel

| Step of a frame | Vanilla | With Ruby |
|---|---|---|
| Colours, opacity and position of the objects on screen | one core | several, for the ~90% of objects without special behaviour (`src/core/ObjectPainter.hpp`) |
| Draw order and corner positions of all sprites | one core | several (`src/core/BatchPreparer.hpp`) |
| Physics, triggers, culling, animated and pulsing objects | one core | one core, the game's own code |
| OpenGL calls | one core | one core, the game's own code |

The last two rows are why the gain has a limit: every physics step depends on the one before, and OpenGL takes commands from one thread.

`src/EngineCheck.cpp` makes sure that the functions involved are the expected ones and that no other mod has hooked them. It contains addresses for 2.2081, so another game version needs new ones.

## Build (Linux)

```bash
./build.sh
```

makes `build/voduff.ruby.geode`. `./build.sh --install` also copies it into the game.

## Tests

- `./build.sh --verify` makes a slow version that does every frame twice from the same state, once by Ruby and once by the game, and compares all bytes of all objects, sprites, vertices and the draw order. The results are in Geode's log.
- `./build.sh --bench` makes a second mod that plays a level file at a fixed timestep and measures each step. `bench/src/main.cpp` lists its environment variables. It does nothing without them, but doesn't belong in a normal installation.

Runs differ by 10% and more, so compare several, alternating with and without Ruby.

## Measured

Ryzen 9 7950X3D, RTX 5080, Proton, 1920x1080, no frame limit, median of three runs each:

| Level | Timestep | Whole run | Heaviest 300 frames |
|---|---|---|---|
| Thinking Space II | 1/60 s | 702 to 969 fps (+38%) | 451 to 682 fps (+51%) |
| Thinking Space II | 1/240 s | 809 to 1195 fps (+48%) | 495 to 930 fps (+88%) |
| Amethyst | 1/60 s | 870 to 1066 fps (+23%) | 577 to 660 fps (+14%) |
| Amethyst | 1/240 s | 1172 to 1337 fps (+14%) | 892 to 1008 fps (+13%) |
| Melon River (start, little on screen) | 1/60 s | 1580 to 1584 fps | 871 to 922 fps |

The runs with 1/240 s used seven extra threads, the others the default of five.
