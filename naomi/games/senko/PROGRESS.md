# Senko no Ronde (NAOMI, GD-ROM, set senko: Japan, Rev. A, GDL-0030A): progress

G.Rev's 2005 one-on-one shooter. It has what the other games here have. Everything below was seen headless, on pictures
and in windows started by checks; nobody has played it by hand, and its sound was not listened to.

## State (2026-12-26)

- Boots in C++ (no BIOS) through the Japan-only warning (a switch skips it), the attract and the title; free play; the
  character, cartridge and mode selects; matches against the computer and between two players, with boss forms.
- Picture: level 1 at the board (`video_source = board`), widescreen in matches (game.cfg, docs/VIDEO.md); the select
  screens stay 4:3. Seen in the intro, the rounds and a boss form.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  The custom soundtrack's songs are the game's own numbers; a stage's is its character's, and another when both players have that character.
- Training session: player 1 chooses both characters and cartridges (the select's clock kept), then the stage the row
  has. Start over: where the round began, sides swapped or not.
- The dummy keeps still, records, replays, answers with a button, or is played by the game. No jump or crouch: the game
  is seen from above.
- Hit boxes: what the game's own test is given (senko.h kTestHits), drawn before it runs.
- Input lag: 5 frames in a match, 1 with Newest controls and Draw at once (docs/LATENCY.md).
- Online: a match's result is read from the rounds won, so a set counts.

## Finding things

- Start = 0x8000, buttons 0x0200 (action), 0x0100 (main), 0x0080 (sub). tools/explore.sh has the way into a match (from
  about frame 4300) and "cast", sessions with every character on both sides.
- `--random` presses Start too: a run with it gets a challenger's select.
- **What plays a Rounder is an object of its own** (senko.h kPlays). The computer's is put around the player's by a
  constructor each character has two of (one a cartridge). "Played by the game" calls those same routines from the hook
  on the hit test, and lets the object go through its own table. A boss form puts another around whichever is there, so
  the change waits for its end.
- **The computer goes by how much of the round is gone** (thresholds at 1/8, and at 1/2 for some). With the clock held
  full it walks to its first place and stays there, so against the computer a held clock runs on to three quarters.
- The game says "fighting" for one frame as a match loads, before START holds the players: kNotYet tells it.

## Next

1. Frame data; guarding rows, if the game has a guard to hold.
2. The Special (senkosp, GDL-0038) as a second version.
3. The sound driver in C++.
