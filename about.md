# Ruby

Geometry Dash prepares everything it draws on **one** CPU core. Ruby shares that work out over several, so busy levels run at a higher frame rate. The picture stays the same.

It helps most in levels with thousands of objects on screen. Where there is little to draw, or where the time goes into physics and triggers, it makes no real difference and mostly keeps out of the way.

## Settings

- **Enabled**: can be switched at any time, even in a level.
- **Extra Threads**: 0 picks a number for your CPU.
- **Stay On One Chip**: for CPUs made of several chips, like many Ryzen 9 ones. Leave it on.

Turn off vertical sync to get all of it: with it, the game waits for the screen anyway.

If another mod changes the same parts of the engine, Ruby leaves those parts alone and says so in the log.
