# The model viewer

**Alternative modes, Model viewer, Start** (the 2D fighting games: Marvel vs. Capcom 2, both sets of Capcom vs. SNK 2, Street
Fighter Zero 3 Upper, The King of Fighters XI, NeoGeo Battle Coliseum, Samurai Shodown VI, The Rumble Fish and The Rumble Fish 2,
Fist of the North Star, the two Guilty Gear XX games and Melty Blood Actress Again): one character by itself, on any stage or on
white, black, grey or green, from a quarter of its own size to 25 times. Everything is on a panel beside the character, worked
with player 1's controls (the panel names the buttons as the game does):

| Control | What it does |
| --- | --- |
| Up, Down | Choose a row: Character, Background, Size, Animation, Frame, Play all, Speed, Repeat after, Save picture, Save animation |
| Left, Right | Change it (hold to go faster); on Frame, stop and step a frame |
| First button | Pause and play; on a Save row, save |
| Second button held, and the stick | Move the view |
| Third button | Put the view and the character back in the middle |
| Fourth button | Put the panel away; the stick then goes through the animations and the sizes |
| Start | Play as the character, and back |

A choice that is not as it is to begin with has its value in yellow. The bar under the rows is the animation's frames, each
as wide as the time it is shown for. Another character or stage takes a few seconds: the game goes to a new round with it.

**Save picture** saves the character as shown, on a see-through background, as a PNG. **Save animation** makes a folder of
the animation: each frame as a PNG, a sheet of them all, a looping animated PNG and GIF with the game's own timing (at the
viewer's Speed), and `animation.json` (each frame's time in sixtieths of a second, and where the character stands). They go
in `exports/` beside your saves. The menu's **Export** page has their size (1x to 16x), SVG copies, and Show pictures folder.

The viewer is always 4:3, and its fight is not one to save, rewind or keep a replay of. How it works, and how a game gets
one: [ADDING_A_GAME.md](ADDING_A_GAME.md#the-model-viewers-facts-a-2d-fighting-game).

## The color editor

**Alternative modes, Color editor, Start**: the model viewer with a panel to change a character's colors while you watch, each
button's set apart. Three pages, which the fourth button goes through:

- **Fighter**: the character, the button whose colors they are, the background, the size, and the animation.
- **Colors**: the part (the body or an effect), the color, how much changes with it (**This color**, **Its shades**,
  **Whole part** or **Everything**), and sliders for hue, saturation and brightness, or red, green and blue. What a change
  reaches is underlined and blinks on the character as it is chosen. **Locked** colors are changed by nothing.
- **Set**: presets, random colors, undo and redo, copy and paste, the game's colors back, and Save picture.

Press the first button on the **Colors** page to point at a color on the character with the stick, and press it again to
take it; tap the second button to undo (or hold it with the stick to move the view); hold the third button to compare with
the game's own colors; press Start to try them in play.

Changes are saved as you go in `palettes/<Character>.txt` beside your saves (**Show palettes folder**) and used in every
fight (**Custom colors**, Display). Only the picture changes: save states, rewind, match replays and online play are the
same with them and without, and online each player sees their own. Presets are saved in `palettes/presets/<Character>/`.
