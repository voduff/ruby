# Ruby

Geometry Dash does all its drawing work on one CPU core. Ruby spreads it over several. Busy levels run about twice as fast on 4 cores and look the same.

It won't help if your graphics card is the slow part, or in levels with little on screen.

## Settings

- **Enabled**: can be switched at any time, even in a level.
- **Extra Threads**: 0 picks a number for your CPU.
- **Stay On One Chip**: for CPUs made of several chips, like many Ryzen 9 ones. Leave it on.

Turn vertical sync off, or the game will keep waiting for your screen.

If another mod changes the same parts of the engine, Ruby leaves those parts alone and says so in the log.
