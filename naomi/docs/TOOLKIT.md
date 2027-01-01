# The toolkit

A toolkit for native ports of Sega NAOMI arcade games: the SH-4 game code translated to C++, the board's hardware
written fresh, and the features of the [cps2recomp](https://github.com/tmcleroy/cps2recomp) ports (training mode,
alternative modes, widescreen, online play) on top. First games: Marvel vs. Capcom 2 and Capcom vs. SNK 2.

Early work: Marvel vs. Capcom 2 plays from the NAOMI BIOS through to fights, at full speed with the GPU renderer at
up to four times the board's resolution, with music and sound, keyboard and gamepads, save states, remapping and free
play. Capcom vs. SNK 2 (the GD-ROM version, read from your disc image) plays from boot through select into fights,
with free play.

Training mode, in both: open the in-game menu (Esc, or the left stick's click) and go to the Training tab and press Start.
The game goes straight to the character select with both players in; your controls choose your team, then the other's.
The fight has no clock and health that stays full, with an input display, a damage and combo readout, frame data
(CvS2: on hit only), hit boxes, and a dummy that stands, crouches, jumps, guards (high or low as each attack needs),
gets up from knock-downs as you choose (MvC2 rolling away, CvS2 with a safe fall), or records and replays you. Start
over (Backspace, or a gamepad's left shoulder) puts the round back as it began: in the middle with sides swapped or
not, or in a corner. Both let you choose the stage.

Both have widescreen: fights in 16:9 with the stage shown past the board's edges and the HUD at the picture's edges.

Guilty Gear XX (GD-ROM too, by Arc System Works: another graphics library than the Capcom games', and a later
build of the sound driver) boots and plays through select into fights, with free play; its picture is taken where the
library's work reaches the board, and its sound driver (AM2's 1.78h) is the C++ one
too (games/ggxx/PROGRESS.md).

One launcher (MARE's) for every game: point it at the folder with your sets and play any of them.

Runs on macOS (Apple silicon), Linux x86_64 (Steam Deck and Steam Machine included) and Windows (MARE's `tools/release/linux.sh` and `tools/release/windows.sh`).

You need your own copy of each game's ROM set (for the GD-ROM games, the disc image too); the NAOMI BIOS is not
needed: the board starts in C++. None are included.
