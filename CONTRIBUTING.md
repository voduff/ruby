# Contributing

Ruby has one promise: **the game looks and plays exactly as without it, only faster.** A change that breaks this isn't worth any frame rate.

## Before you start

Open an issue for anything bigger than a fix, and say what you want to speed up and how long it takes now. Many ideas turn out not to matter: the branch `experiment/direct-vertices` was one that made things slower.

For a bug, please add:

- the versions of Ruby, Geode and the game, and your CPU
- the level and roughly where in it
- Geode's log, and the crash log if there is one
- whether it still happens with **Enabled** switched off, and without other mods

## Rules for the code

1. **Same results, to the last bit.** Use the game's operations in the game's order. `a + (b + c)` is not `(a + b) + c`.
2. **Threads only touch what belongs to them.** One object and its sprites, or one batch node. Everything shared is only read. No OpenGL, no `rand()`, and no `retain()` or `release()` on a helper thread.
3. **All or nothing.** Decide whether an object can be handled before changing it. If not, leave it to the game untouched.
4. **No physics.** What decides over life and death stays with the game.
5. **Give way to other mods.** Every function that Ruby replaces or calls from a thread belongs in the lists in [EngineCheck.cpp](src/EngineCheck.cpp), so that Ruby steps back when someone has hooked it.
6. **No guessed offsets.** Read them from the 2.2081 machine code. Where the bindings have a name for a field, use the name, and a `static_assert` if the code relies on where it is.

Comments say why, not what. Names are written out. Otherwise, follow the code around you.

## Check that nothing changes

```bash
./build.sh --verify
```

This makes `build-verify/voduff.ruby.geode`. Play with it like with any other mod. It is slow, and writes lines like these into Geode's log every 250 frames:

```
verify: 1000 frames, 9113661 sprites, ... | different: 0 sprites, 0 vertex arrays, 0 orders, 0 atlases
verify colours: 1986 frames, 8916122 objects, 8644501 painted by Ruby | different: 0 objects, ...
```

Every number after `different:`, up to the next `|`, has to be 0. Also look at the numbers before it: a check of 0 objects proves nothing.

Try at least three levels, among them one with moving and animated objects and one with "link visible" triggers. Restart a few times, leave the level and come back, and playtest in the editor. If you add a new step, add a check for it to [Verifier.hpp](src/core/Verifier.hpp).

## Measure it

```bash
./build.sh --bench
```

This makes a second mod, `bench/build/voduff.ruby-bench.geode`, that plays a level at a fixed timestep and then closes the game. It is controlled by environment variables, which are listed at the top of [bench/src/main.cpp](bench/src/main.cpp). The most important ones:

| Variable | Meaning |
|---|---|
| `RUBY_BENCH` | file with the level string, the `k4` entry of a `.gmd` file. The mod does nothing without it |
| `RUBY_BENCH_OUT` | existing folder for `times.csv` |
| `RUBY_BENCH_FRAMES` | how many frames to run |
| `RUBY_BENCH_DT` | timestep in seconds, such as `0.0041666667` |
| `RUBY_BENCH_PROFILE` | `1` samples which function the main thread is in |

`./build.sh --timing` makes a version of Ruby that logs how long each of its steps takes.

Use a copy of the game for this, not the one with your saves. To get numbers that mean something:

- Do at least three runs each, **alternating** between before and after. Single runs differ by 10% and more.
- Close everything else. A second game can double the times.
- Don't tie the game to certain cores, unless you do it for both sides and say so.
- Look at the log to see that Ruby was really on.
- Test a level with little on screen, too.

## Another version of the game

`mod.json`, [EngineCheck.cpp](src/EngineCheck.cpp), [ObjectPainter.hpp](src/core/ObjectPainter.hpp), [SectionCuller.hpp](src/core/SectionCuller.hpp) and [BatchPreparer.hpp](src/core/BatchPreparer.hpp) depend on 2.2081. For another version, every address, field and virtual function in there has to be looked up again, and the functions that Ruby replaces have to be compared with the new ones. Changing `mod.json` alone will crash.

## Pull requests

- One topic each, branched from `main`.
- Say what changes and why, with the output of the verify build and your measurements from before and after, including the ones that got worse.
- Commit messages start with what the commit does: "Sort sprites with less work".
- If you used AI, say so. You answer for the code either way.

The pictures in the README come from [docs/images/src](docs/images/src). `render.sh` there makes them again.
