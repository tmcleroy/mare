# Virtua Tennis 2 (NAOMI, GD-ROM, set vtennis2: Rev A, GDS-0015A): progress

Sega's (Hitmaker's) 2001 arcade tennis for one or two players, Power Smash 2 in Japan. Started 2026-12-08.

## State (2026-12-08)

- The board's DIMM, the GD-ROM and its PIC (317-0318-com) as the other GD-ROM games': nothing new in the machine.
  Boots in C++ (no BIOS) through Created by Hitmaker, the title, the parental advisory, the player profiles (Serena
  and Venus Williams, Tim Henman...), How to Play and the women's singles rankings; free play; the player select (men's
  singles, its clock picks for you), the round's card (1st round, London), a match against the computer with its score
  boards and speed readout, the point replays, and two players against each other.
- The point replays: the game draws the replay into a texture (FB_W_SOF1 0x0176C140, its bit 24 set: 565, 640 wide)
  each frame, then draws the frame with that texture on a quad over the last one (the replay's afterimage trail). The
  soft renderer's write-out put every picture through the 32-bit path, so the texture read back through the 64-bit
  path was two pictures a column apart, stretched. Bit 24 now writes in the texture's order (video/soft_render.cpp,
  as Flycast's render to texture). The GPU renderer keeps its pictures to itself, so in the window a render into a
  texture goes to the software renderer too (Naomi::texturesByBoard): at every Resolution. Seen headless only.
- Free play: the credits, a byte at 0x0C2DBE70, kept at 9 when under 2. Found from dumps at 0, 1 and 2 coins (14
  bytes matched); set to 7 from the attract, only this one turned INSERT COIN(S) into PRESS START BUTTON.
- Buttons, as How to Play names them: 1 = Top spin ("a fast high shot"), 2 = Slice spin ("a slower low shot"), both
  at once a lob. The stick aims the shot while the button is held; the serve has a power meter.
- Picture: level 1 at the board (`video_source = board`; no routine hooks). 640 x 480, 4:3.
- Widescreen (docs/VIDEO.md, "The 3D games"): a render with 300 solid pieces or more (a court) is wide. The replays
  too: the scene is drawn into the game's texture narrower by 640/854, and the quad that shows it stretched by as much.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Translated: the block list is from a two-player run of random play to frame 9,000 and tools/explore.sh (4 seeds:
  arcade, versus, the attract, the test menu), 32,639 blocks; the last two seeds found 580 more, under 0.01% of what
  ran. `tools/check.sh` gives 7,000 frames of two players' random play the same as the interpreter (6 blocks
  interpreted). Save states: `--state-test` the same over play (3000:3400) and over the first point's replay
  (4550:4750).
- Side art: the title (frame 1000, the copyright and credit lines left out). Cover: libretro's Sega_-_Naomi box art.
- Nothing played by hand, seen in a window or listened to yet.

## Finding things

- Start = 0x8000, button 1 (top spin) = 0x0200, 2 (slice) = 0x0100 (`--press FRAME:COUNT:BITS[:PLAYER]`). The recipe in
  tools/explore.sh: free play, Start at 2200 (the attract, from the power on), button 1 at 2400; the player select's
  clock runs out at about 2700, the round's card, then the match from about 3100. The first point's replay is at
  about 4580-4880.
- `--save-state`/`--load-state` take absolute frame numbers, and a state is saved after its frame: `--frames` must go
  past it.

## Next

1. Hand play: the stick, the shots, the serve meter, two players.
2. Board settings in the menu (games to a match, difficulty); the modes besides men's singles (the attract shows women's singles rankings); hidden players, if any.
3. The sound driver in C++; online play for two.
