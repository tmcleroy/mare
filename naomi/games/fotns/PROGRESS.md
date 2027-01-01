# Fist of the North Star / Hokuto no Ken (Atomiswave, set fotns): progress

The first game on the Atomiswave board (issue #17). "HnK" for short.

## State (2026-11-20)

- Boots in C++ (machine/boot.cpp, BootAtomiswave): no BIOS code runs, and awbios.zip is not needed. Sega's "only in
  Japan" warning at frame 300, Arc System Works' and Sega's logos, the opening movie with its sung lyrics, the title.
  The BIOS still boots for checks (NAOMICOMP_BIOS_BOOT=1, with awbios.zip).
- Plays: coins and Start, or free play; the character select (Kenshiro by default), the character's intro and move
  list, "VERSUS", Stage 1 against Heart; the HUD, the clock, hits land (counter hits, the score). Seen headless only;
  nobody has played it by hand.
- CPU: translated (games/fotns/block_list: the recipe's 4,500 frames, then one round of tools/explore.sh, three seeds
  of games against the computer and of two-player games, the attract loop, the test menu: 48,502 blocks).
  tools/check.sh over the recipe's 3,400 frames: the same, none interpreted. A held-out 15,000-frame random game
  against the computer (seed 77): 212 of 7.4 billion blocks interpreted; 126 fps headless without drawing.
- Picture: level 1 at the board (`video_source = board`), as Guilty Gear XX: the game's graphics library is not
  Kamui2's; the PowerVR model out of the default path. Against the model (`NAOMICOMP_VIDEO_SHADOW=1`) over the recipe:
  2,574 renders compared, none differ; 63,653 interrupt changes, 1.2 million register reads, none differ; frame
  hashes the same with the model (`NAOMICOMP_VIDEO_MODEL=1`) as with the native board.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Features: free play (coins dropped in whenever the credits run low, off the select screen and fights: the game's own
  free-play byte is not the whole setting, see the facts); the Training mode page: a training session (Start: the
  board reset and driven to the select screen with both players in; player 1 chooses, then its controls choose for
  player 2; the fight with health and the clock always kept), Health refill, Infinite time, the Input display, the
  Combo readout, Frame data and the Frame meter; the Dummy page: Action (stand, crouch, jump, guard, crouching guard),
  Guards (all, after a hit, standing, crouching), Reversal, Record and Replay; Hit boxes. Seen headless: a session from
  boot to a fight with the clock at 99, player 1's controls moving player 2's cursor (Raoh to Kenshiro: a mirror
  match); the dummy crouching; the readouts' text; the Combo readout (11, then 8: the health's steps). Player 2's
  Start presses on the session's way in are let through a second apart (the game counts a join late, and a further
  press picks player 2's character). Record and Replay, Start over's places, player 2's pick by player 1's controls
  and the held select clock: see below.
- Frame data, seen headless (Kenshiro's crouching B against Kenshiro): startup 11, active 4, recovery 16 whiffed and
  connected alike (the hit's 13 frames of freeze not counted); -2 on hit, -4 on guard, both as found by pressing a
  button each frame after the stun (the first frame each side could act). A forward jump's B: startup 10, active 2
  (the move ends as the side lands), +16 on hit, +14 on guard. Not compared with published tables (none found yet).
  The meter's cells are drawn by the toolkit's HUD, not in --shot pictures: not seen in a window.
- The dummy's Guards, seen headless: All guards a crouching B crouching and a jumping B standing; Crouching is hit by
  the jumping B (as the game's rules have it); After a hit lets the first crouching B hit and guards the next. All and
  After a hit guard an overhead standing (2026-11-20: the attack's guard type, work area +0x18D, fotns.h): over 16 of
  Kenshiro's moves against All, every contact was guarded, his 6A overhead and his 2D and 3D lows among them (against
  a crouching guard 6A hit, against a standing one 2D and 3D hit). Seen headless.
  Reversal: the dummy's A came out on the first free frame after a hit.
- Start over (2026-11-20): the round as it began, in the middle with the sides swapped or not, or in a corner with
  the sides 94 apart (game.cpp Place: both fighters' x, the camera's target, and the bounds the game holds them in,
  opened to the stage for that frame). The round's start is now kept at the first frame of control, the first frame
  the round's clock goes down: before, it was kept as the fight scene began and Start over played the introductions
  again. Seen headless: all six places on Stage 1 (Kenshiro against Raoh) and both corners on the fountain (against
  Mamiya); a button pressed on the Start over frame came out on the next.
- Input lag (2026-11-22, headless): A pressed on frame 4,320 of a fight; the game takes it the frame after (player 1's
  action 0 after frame 4,320, a standing A after 4,321) and the picture shows it on 4,324, the same with the board's
  PowerVR model (NAOMICOMP_VIDEO_MODEL=1) as with the native video, and the same with the training readouts, hit boxes
  and widescreen on: nothing added. The window's own presentation (GPU, the display) not measured.
- Speed (2026-11-22): the window paces at the board's 59.94 Hz. It ran the game's first 3,000 frames unseen, unheard
  and as fast as it could (600 frames in 3.7 s): the fast boot that skips the NAOMI BIOS's start-up waited for the
  BIOS's hand-over at 0x0C021000, where no block of this game starts. On the Atomiswave it now ends where the board
  starts (port/main.cpp): 600 frames in 11.8 s from the start, Sega's warning and the opening shown.
- Online play (2026-11-22): `--rollback-test 4 --frame-hash` over 598 frames of a fight with both players random: the
  same hashes as a plain run. A match between two copies not run.
- Online sets (2026-12-06): the match result is the match's table of sides' +0xA (src/fotns.h), read in the fight
  scenes and in scene 10, the fight a challenger came into (not one of the scenes known before). Headless, seed 11 of a
  two-player random run: player 1 won the challenger's match (result 1 the frame the game decided it, both sides
  people's), the shots show Raoh's KO of Toki at 1-1. `tools/check_online.sh FIRST_TO=3` does not reach a set here:
  its random play never brings player 2 in (a 200,000-frame run and a 24,000-frame one with NAOMICOMP_SET_LOG: only
  player 1's games against the computer, results 1 with versus 0, not counted).
- Battery RAM: kept already, as the other games' (the window's saves folder, sram.bin, 128 KB on the Atomiswave; the
  game used 0x20-0x2AE3 over the attract loop).
- Widescreen (2026-11-20, docs/VIDEO.md "Fist of the North Star: the render's pieces for calls"): fights in 16:9,
  the stage past the board's edges, the HUD at the edges or as on the board. The game has no library routine to hook,
  so the render's pieces stand for calls and the HUD is told by its depth (game.cfg). Seen headless only (software
  renderer): Stage 1 in both HUD modes, the round's introduction (BATTLE N, DECIDE THE DESTINY stretched across), the
  KO's darkening, and an arcade run through stages 1-8 (bars where the camera reaches a stage's wall: the stage is
  not drawn past it). The GPU renderer through the game binary with a hidden window: Stage 1. The frame hashes are
  the same with it off and on. Not seen in a visible window; the results screen after a match, the ending and GAME
  OVER were drawn wide too (they are under the fight's scene byte). Since 2026-11-20 the picture is wide only while
  the scene's step is 2 to 5 (a round from its fade-in to its KO): the results screen seen 4:3 between two wide
  fights. The ending's pictures and the credits are under the fight's scene and step too: a third byte, 0x8C19F2AC (0
  in every fight, 6 through the ending), keeps them 4:3 (2026-11-22, seen to frame 30,200 of an arcade run; GAME OVER
  had not come yet, not seen since).
- The arcade's order with Kenshiro (an arcade run, each opponent's stage): Heart (the ruined city), Shin (the palace),
  Mamiya and Rei (the fountain), Jagi, Toki (the waterfall), Thouther (the pyramid), Kenoh.
- Hit boxes with the picture they belong to (2026-12-21, runtime/shown_boxes.h): they were two frames ahead of it (a player
  moved in memory: the boxes at once, the picture two frames on; now both together).
- Hit boxes, seen headless (NAOMICOMP_DRAW_BOXES=1): on the heads, bodies and legs standing, crouching and jumping,
  and the crouching B's attack box in front of its fist on its active frames. Projectiles' boxes too (2026-11-20:
  every entry of the game's collision pool, fotns.h): Mamiya's Bow Gun arrow drawn on the arrow as it flies (its
  attack box red, a third kind of box yellow, its body box blue). The overlay itself not seen in a window.

Recipe: `--coin 1500 --coin 1560 --press 1700:10:8000` and `--press F:6:0200` every 90 frames from 1900 to 3400 (the
fight from about frame 2500). With free play: `--features free_play --press 1200:10:8000`.

- Infinite meter and the dummy's recovery (2026-11-23), seen headless: with Infinite meter on, both sides' Boost bars
  show three stocks and the Aura bars full ("GOD FIST BLOW" shown) from a training fight's first frames, and stay so
  with Boost pressed. Recovers: after a forward D knocked player 2 off the ground, "As it falls" lands it and it gets
  up (actions 61, 62, 64, 93, 95); "In the air" recovers (action 92) where it is, "backwards" drifts away from player 1
  (x 1016 to 1233), "forwards" towards it (1016 to 693); none acts after.

- The select clock and Record/Replay (2026-11-23), seen headless: in a session the select screen's TIME stays at
  '20"00 (shown at frames 1,400 and 3,000 with nobody choosing), and a session still goes on to its fight. Record from
  a training fight: player 1's controls walked player 2 forward (action 21), a standing A (111) and back (24); Replay
  then played that over and over.

- The dummy as the computer (2026-11-23), seen headless: with Action at CPU from a session's Start, player 2 plays
  as the arcade's computer does (Heart walked, jumped and attacked: actions 143, 16, 13, 167, 9, 219, across the stage;
  Kenshiro the same: 143, 161, 21, 164, 156), Start over keeps it (Heart's two-hit combo after one), and Action set to
  something else mid-fight gives player 2 back its controls at once (standing, then walking with its stick).
  Chosen mid-session, CPU begins with the session's next Start (the game sets the computer up as a fight starts).

- CPU difficulty (2026-11-23), seen headless: with the dummy on CPU against player 1 on random play over 1,600
  frames, player 2 attacked 26% of the time at Beginner, 35% at Normal, 48% at Maniac (guarding 6%, 2%, 14%). The
  level is the match's difficulty byte (+0x28), held through the session from its Start.

- Gets up (2026-11-23), seen headless: after a forward D knocked player 2 down, "At once" lies 4 frames (action 93) and
  gets up (95); "Late" holds down as it lies: 20 frames, then up. HnK has no rolling get-up: each direction and
  button pressed as it lay changed nothing but the move after it.
- Unlock everything: none made. The arcade's select screen has ten characters from the start (Kenshiro, Raoh, Toki,
  Jagi, Shin, Rei, Juda, Thouther, Heart, Mamiya); whether any are hidden behind a code or a setting is not checked.

## Model viewer (2026-12-25)

All ten characters, each on any of ten stages (a two-player fight is on player 2's character's, so the Stage row is named
by whose it is). The animations are the entries of the character's animation bank; each frame is one of its command
lists, shown by setting the fighter's animation player a frame short and letting the game's step run it.

- The player is at the fighter record's +0xC4; 0x8C03321C sets an animation and 0x8C03300C steps it. The bank:
  at +0x34 of one of the 60-byte records at *(0x8C19EC54); a fighter's is the one with its character (+0) and side
  (+8, low bit), as 0x8C017890 finds it, with its pictures (+0x14), images (+0x24) and load lists (+0x28).
- Pictures with a place in video memory (header +0x10) are not loaded in a round: A97, A99, A102 and more of each
  character (28 to 72 of them) drew blocks of other data. The game loads them by the load list of the animation that
  begins a move (0x8C033310, called for the waiting change flagged 0x10000000 with the animation at +0x10 of the
  player). The viewer asks for that. An animation with such pictures and no list of its own (a move's later part) is
  given the nearest list that has all of them, by the data (ListFor): Kenshiro 13, Raoh 24, Toki 6, Jagi 12, Shin 8,
  Rei 2, Juda 2, Thouther 0, Heart 15, Mamiya 4. Every one of the 416 animations that need a load has such a list, so
  none is left out.
- A list's pictures come from the ROM at about one a frame, and a frame's picture is decompressed when the frame
  begins and kept while it stays: asked once, the first frames stayed blocks. So after the first load the fighter is
  shown standing for a few frames (6, and one for each picture of the list before the first one drawn) and the load is
  asked again. The viewer's clock does not wait, so "Play all" can pass a very short animation while it still stands.
- An animation shown alone leaves what the move's end would undo in a fight: capes, dust and beams stayed, a special's
  blue or red stayed in the stage's place, Heart stayed red, Juda pink and small, and Rei's A165 left looping made
  effects until the game chained the fighter to itself and walked that chain for ever (after some 550 frames). So as each
  animation starts, also each time round, all is put back as the round began (model.cpp Clear): objects that were not
  there are ended as the game ends them, what is attached to a fighter (+0x6C: dust makers) and the picture behind are
  dropped by the game's own routines (0x8C0CFA0E, 0x8C0EB26C, called after 0x8C0E8AB0), and both work areas, the
  records' scale and the palette are put back. A special's portrait and background are left until 30 frames old: taken
  away while they were still loading (Heart's A188 is two frames long), the game froze.
- Not solved: after some three minutes of Play all without a stop, loads can overwrite part of the stage's pictures until
  the viewer is left (Thouther's second time round, a little of it with Jagi); and a very short animation of Heart's can
  still show blocks in passing.
- The select's cursors are words at +0xF8 and +0xFC of the select's record (0x8C14FE5C points to it); written, then
  chosen with A (the viewer presses it). A player 2 that joins so is a challenger: the fight's scene is 10.
- Sprites are told apart by depth and palette (model.cpp Part): stage and its people, fighters and what they throw, HUD.
- Each animation starts from the middle of the ground (its own moves would leave the fighter at a wall or over the
  picture's top). Only the 0x80808080 copy is the shadow; other half-lit sprites are
  effects.
- Exported pictures are cut wrong where the game's fog is on: video/model_view.cpp's AddPlain (shared) does not turn
  fog off (TSP 0x20000000; with 0x20800000, tried in a scratch copy, the picture is transparent and cropped).
- Player 2 is held under the ground, 200 to the side: at the same x the game still pushed the two apart.

## Facts found

- The set: MAME's `fotns` (aw2c: two Dreamcast controllers). The program ROM ax1901p01.ic18 at 0, the seven mask ROMs
  from 0x1000000. The header (unscrambled) starts "SYSTEM_X_APP", "SEGA CORPORATION.", "HOKUTO NO KEN", the date
  "20051224"; its word at 0x58 puts the mask ROMs' area at 0x1000000; the words at 0x60-0x6C: the program at 0x100 in
  the cart, to 0x8C010000, 0x30EFE0 bytes, entered at 0x8C010000 (uncached). ax1901f01.bin (4 bytes) is the cart's
  CPLD, not read: the ROM board's key is found from the header at load.
- The BIOS (Sammy's bios1.ic23, as it is): its loader at 0x8A0 copies the program by DMA from the header's words and
  jumps; before that it waits a number of vertical blanks (0x97A; MAME patches its loop at 0x98E out) and tests RAM.
  It leaves nothing in RAM but the RAM test's fill, and nothing in the battery RAM. The game calls none of its code.
- The game reads the BIOS's space as data: the flash's upper half (0x10000 on: the operator's settings; erased in the
  dumps, so the game takes its defaults), and through pointers still null in its first frames (a table of pointers at
  0x8C1A8D2C, read by 0x8C0FF294) the BIOS's code at 0x000, 0x00D, 0x010, 0x0E0 and 0x10C (all of them over the
  attract loop and long random games: NAOMICOMP_BIOS_READS=1).
- Coins and credits: Sammy's coin library (0x8C11D800-0x8C11F800) works on a record from 0x8C1C1434 (fotns.h). Its
  first byte is free play; +0x0C (0x8C1C1440) the credits shown; +0x0E (0x8C1C1442) set once a credit is in. The
  routine at 0x8C11E7A6 decides whether a player may start: free play first, then per-player credits (+6), then
  +0x0E. The settings copied from the flash are at 0x8C1C14AC-0x8C1C14FF.
- Each side's work area: a pointer each at 0x8C1A8D2C (null until the fight is set up). Health +0x98 (16 bits, 192
  full; 0x8C0FFAD4 adds to it, clamped 0..192), the refill limit +0x9E (health lost above it comes back, a point a
  frame). Found: the score's writer (0x8C10049C, watched with NAOMICOMP_WATCH) is called from the hit routine
  (0x8C02597A), whose registers held the work areas; then RAM compared over three single hits.
- The match's state at *(0x8C13BCC0): the score +0x1EC (32 bits a side), the round's clock in frames +0x248 (the
  seconds shown copied to 0x8C1A8D24). HnK's round starts with 77 on the clock here (the board's setting).
- Each side's fighter record: *(*(0x8C1525B4) + 0x40 + 4 * side), 0xEC bytes: x a float at +0x2C (a copy at +0x34),
  facing a byte at +0x52 (1 right, 0xFF left), the character object's pointer at +0xCC (0x490 bytes, hit box lists).
  Found from the hit routine's registers, then RAM compared walking each way and jumping over the other side.
- Each player's entry, 0x50 bytes from 0x8C1A81A8: +4 is 1 once the player is in (the Start handler 0x8C083214 sets
  it as it spends the credit). A second player joins at the select screen with Start (the screen shows CHALLENGER).
- The collision pool (fotns.h kCollisionPool): 48 objects of 0x490 bytes from the pointer at 0x8C19EFC0, the
  characters' and the projectiles'. Kenshiro's was the first entry in both fights tried, the other side's the second
  (Raoh) or the fourth (Mamiya).
- Each player's choice on the select screen: 0x8C19F658, player 2's 0x24 on (fotns.h kChosen), 1 from the frame the
  game takes the button. The session followed choices from the controls before and missed player 1's when the game
  took it sooner, and stopped handing player 1's controls to player 2 when the screen's step went from 2 to 3 (player
  2's cursor's first move; 4 once its list scrolls): so player 2 could not be chosen in a session (2026-11-20,
  fixed: player 1's controls now step player 2's cursor and choose for it; seen headless, all nine steps from Raoh
  round to Kenshiro). tools/check_wide_edges.sh GAME=fotns then passes for all ten characters' stages, both corners
  (stages 0-7 run with the steps 30 frames apart, 8 and 9 with the script as it is, 40 apart).
- The select screen's order, going down (each player's list): Kenshiro, Raoh, Toki, Jagi, Shin, Rei, Juda, Thouther,
  Heart, Mamiya. Player 2's own button picks, and the screen ends once both have (without the session's routing).
- An attack's guard type: the work area's +0x18D (0x10 overhead, 0x08 low, else either way; 0xFC a jumping attack),
  set from the move's first frame. In a `--load-state` run, `--training` starts the session's way to the select screen
  again, which holds the controls at nothing: gave the features with `--features` instead (fixed since: below). The C button is
  the 0x0080 bit in `--press`, as game.cpp's kReversalButtons has it, though standing, 6 and 3 C showed no attack
  box in the run tried. Headless states made with `--training` keep the session after the board now, and one without
  it starts the session where the board is (session::Resume), not on its way to the select screen again.
- Hit stun: each side's work area +0x100 is 1 from a hit until the side is free (+0x102, +0x104 the same; +0x108 15).
  Player 1's object +0x14 is 0 for about 12 frames through its attack (not yet used: frame data). The record's +0x12
  (and the object's +0x402) an action number: 13 standing, 41 reeling, 0 between.
- The scene (0x8C1A8EDA: 1 title, 2 select screen, 7, 8 or 9 fight: an arcade run's stages 1-3 had 7, 4 and 5 had 8,
  a two-player fight (a training session's) 9: training sessions were pillarboxed until 9 was known) and its step (0x8C1C2E81: 2 while choosing); 0x8C1FCADC
  1 once the round is fought (the clock starts with it). A player's choice is followed from the controls (a choosing
  button pressed half a second into the select screen; player 1's pick ends the screen about 50 frames later): the
  game's own per-player record of it is not found (the bytes that change are animation counters, and one candidate
  was a timer reading in an event ring).
- Each side's state byte (work area +0): 0x02 standing, 0x04 crouching, 0x08 in the air, 0x10 in a hit's stun, 0x40
  guarding (on as an attack starts while the side holds back, before it can hit: the game's proximity guard; off on
  the last frame of guard stun), 0x80 can act (off through the side's own attacks and stuns). +0xF9 1 through the
  side's own attack (startup to recovery). +0x130 a frame count (16 bits) that starts again at 0 as an attack connects
  with the side and stands still through the freeze on both sides. The character object's +0x14 is 0 while the side's
  attack box is out (and through the freeze), 1 the rest of the time. +0xA5 is 1 while the other side's attack box is
  out; +0xE2 (16 bits) is added to at each contact by 0x8C100FDC (2 guarded, 4 hit, 8 the attacker: a gauge, not a
  type); +0xDC counts the hit's stun down. The record's +0x30 is y (a float: 984 on the ground on Stage 1). Actions
  (record +0x12): 0 standing, 5 crouching, 6 standing up, 9 a jump, 35-37 crouching guard (proximity, stun, its
  end: the side can act from 37's first frame), 44 reeling from a crouching B, 111 a standing A, 123 Kenshiro's
  crouching B. Found from RAM each frame over a crouching B whiffed, guarded and hit, and a forward jump.
- The boxes: the character object's +0x0C count, then entries of 0x18 bytes from +0x10 (a pointer, the kind: 0
  attack, 1 body; left, top, right, bottom as floats in the stage's units); the camera's left and top edges at
  0x8C19E9AC and 0x8C19E9B0, drawn one to one to the 640 x 480 picture (fotns.h).
- The picture: every sprite through 0x8C06C026 (a polygon header from the record at 0x8C1CBAF0, then the vertices by
  0x8C06BEBA from a record of pointers, the depth from 0x8C19F31C), called from a sprite-list walker for stage,
  fighters and HUD alike; each layer at its own depth (1/w): stage 59990-62000, fighters 43400-44301, top HUD
  55900-56100, bottom gauges 21990-21999, text 1 (Stage 1). The camera is an object at 0x8C19E99C: +8 the view's width
  (640.0, which also centres the view: held at 854 the whole picture moved), +0x10 left, +0x14 top (fotns.h's
  kCameraLeft and kCameraTop). Found with NAOMICOMP_SCENE_DUMP, the blocks run in a frame (NAOMICOMP_INTERPRETED with
  --cpu blocks) and the code that writes the store queues.
- The game reads its files through the ROM board's MPR registers (first file index, file offset) from 0x8C16C4E2 and
  by record index from 0x8C16C43A.
- The gauges: Aura a float at the work area's +0xB0 (0 to 256; 0x8C100084 adds to it), Boost +0xE2 (16 bits, 0 to
  222, three stocks of 74; 0x8C100FDC adds to it); each bar's entry (16 bytes a side from 0x8C1A8CD8 and 0x8C1A8CF8)
  is set by 0x8C0DF6D8 and 0x8C0DFEC4 with the values before and after (fotns.h). Found from RAM over a run of hits,
  pokes, and the bars' writer (NAOMICOMP_WATCH). The recovery in the air: any button tapped while the side is hit off
  the ground (state 0x38), once the game allows it: action 92, then 10 falling, 11 landing; the stick moves it.
- The select screen's clock: a count in thirtieths of a second at +0x124 of the record *(0x8C14FE5C) points to (600 as
  the screen opens; null before the first select screen). Found as the value that fell steadily on a session's select
  screen (487 at TIME '16"20), then held: the clock shown stood still. (A search by whole seconds, 60 or 100 a second
  had missed it: it goes one off every two frames.)
- The game's computer player: the match's table of sides (12 bytes each from the match's +0x218; +1 is 1 for a side the
  computer plays: player 2 against the computer, both in the attract demo; 0x8C015192 reads it) is read as each fight
  starts (0x8C0147A8, for both sides: 0x8C1048D4 (side, 1) sets the side's control mode from it, then 0x8C107F34,
  0x8C0E821A, 0x8C103ADC set the side up). The control mode: a word at the start of each pad's record (0xB98 bytes
  each from 0x8C19BD80; player 2's 0x8C19C918): 0 a person's pad, 1 the computer, 2 the demo's recording. Found by
  copying a training fight's values into a fight against the computer, half at a time (tools: --poke lists from RAM
  dumps), until the computer stopped: this word alone. Set alone in a training fight, it is not enough (the computer's
  state is made as the fight starts); the table's byte set from the select screen on is. Calling 0x8C0147A8 again in
  a fight did not start it. The work area's +0x95 (1 a person, 0 the computer) only feeds the HUD's bars (0x8C101354).
  A side's input word is the work area's +0x170 (0x8C0FF4FA), copied there by 0x8C027EF0 from the move scripts.
- The difficulty: the match's +0x28 (0 Beginner to 4 Maniac, the test menu's names), copied from the board's settings
  as a game begins. Found through the test menu (the system menu's Configuration, Game settings: the test switch moves,
  the service switch picks): Maniac saved, then a fight against the computer, against one at Normal. The menu's own
  copy (0x8C1A8894) and 0x8C1A830C play no part in a fight. Set at frame 3,600 (after the select screen) the
  computer did not change; from frame 1,000 on it did: it is read as the computer is set up, before the fight starts.

## Not there yet

- Guest stages: naomicomp has none to trade (its "guest" is the guest CPU).
- A Stage row: a two-player fight is on player 2's character's stage (fotns.h), so choosing the dummy's character
  chooses the stage, as in Guilty Gear XX; no byte that sets it found.
- The board's settings (the flash's format; erased in the dumps, so the game takes its defaults): the game's copy of
  them is at 0x8C1C14AC-0x8C1C14FF, small indexes (01, 03, 05, 0F), not the
  values (the clock's 77 is not there): which is which needs the test menu's choices mapped.
- RAM is the NAOMI's 32 MB; the Atomiswave has 16 MB (0x0D000000 a mirror of 0x0C000000). Nothing has needed it yet.

Not in the viewer: the thin streaks of rain in front of the fighters on the stage where Jagi is player 2 (they are drawn among the panel). All ten
stages were compared with the game's own picture at a wall on the final code; nothing else was missing.
