# The King of Fighters XI (Atomiswave, set kofxi): progress

SNK Playmore's 2005 fighter of three-a-side teams (the date in the program: 7 August 2005), on Sammy's Atomiswave
(published by Sega).

## State (2026-12-23)

- The set: MAME's `kofxi`, every file's CRC and SHA-1 as MAME's `dc_atomiswave.cpp` lists them. The cart is the later
  FMEM/MROM kind: 0x14000000 bytes of ROM space, its seven mask ROMs at 0x2000000-0x12000000 with gaps (the board's bank
  select, already in machine/aw_cart.h). Its key is worked out at load as for the other Atomiswave games; nothing in the
  toolkit needed changing.
- Boots in C++ with no BIOS code run: the warning, the SEGA and SNK Playmore logos, the opening, the title, the attract
  show's match; the how-to-play screens, the character select, the leader's and the order's choice, the matches, the
  winner's screen, the next opponent.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless (the software renderer), and in the game program with its window hidden (the GPU renderer at 2x, widescreen
  with the hit boxes, in the middle of two stages); nobody has played it or listened to it.

- CPU: translated (block_list: 29,462 blocks, from the attract loop, the test menu, games against the computer to the last
  matches, continues, two-player games with rematches, and training sessions with each of the forty characters, the game
  playing player 2 in half of them). Held-out random runs: 16,000 frames against the computer 9 of 3.9 billion blocks
  interpreted, 16,000 of two players 1, 20,000 of rematch after rematch none, 12,000 of a training session with the game
  playing player 2 five.
- Checks (2026-12-23, the last on the merged tree): tools/check.sh 4,500 frames of a game and 3,500 of a training session
  the same; --state-test 6000:6300 in a two-player match the same after loading (in a training session it differs when
  somebody was hit just before: the moment that Health refills waits is counted outside the board; with the refill at once
  it is the same); --rollback-test 4 over 4,000 frames of two players and 3,600 of a training session the same hashes;
  tools/check_online.sh 5,000 frames the same on both sides; tools/check_dummy.py every line.

## Facts found

All in src/kofxi.h, each with how it was found. In short:

- **The developers' debug pages are still in the program**, with their words: a table of 63 switches at 0x8C126DF8 (16
  bytes each: which word, the bit, the name's address, a colour) for three words of 32 bits at 0x8C35AB38, and a page of
  a fighter's words (0x8C12C5E0, filled by 0x8C0B95A4), which named the fields of a fighter's object and its member's
  record. The words are 0 on a board. Bits seen to work: 0x10 of the first stops the match's clock; the third's low seven
  are the hidden characters. Bits still tested, not tried or no effect seen: 0x800 of the first (a rectangle drawn for each
  box: tested, nothing seen on the picture; its code says how the boxes are worked out), 0x4000, 0x8000, 0x100000, 0x80 of the third. "No Life" (2) is tested nowhere.
- The credits: 0x8C38C542 (16 bits). Of the words that were 0, 1, 2 and 3 with those coins in, most only count coins and
  are not less for a Start: 0x8C38C568, taken first, was one, and free play stopped after three credits (2026-12-23).
- The scene 0x8C27CB64 and its kind 0x8C27CB65, who is in 0x8C27CB68, the match's clock 0x8C27CB78, the frames fought
  0x8C27CB80, all in one record the match keeps from 0x8C27CB60.
- Each side's team, 0x1F8 bytes from 0x8C27CBA4: who plays it, the match's result, the order, the power and skill
  gauges, the three members' tasks and records.
- A fighter's object: its place, its state words, how its attack has to be guarded, its boxes (the mask of those there
  at +0x285, ten bytes each from +0x314: across and up from its place, a kind, half its width and height, all times its
  scale at +0x90, 2 here; 0x20 and up attack boxes), who works it.
- What the game tests for hits: a list of objects and their flags, eight bytes each from 0x8C35A79C, the count (16 bits)
  at 0x8C35A99C, projectiles among them.
- The computer's level, 0x8C131E2A and 0x8C131E29 (0 to 7), read again as it decides.
- The board's game settings while it runs: 0x8C369E10 play time, 0x8C369E11 difficulty (0-7), 0x8C369E13 versus limit,
  0x8C369E19 bits (1 blood, 2 flash, 4 continue, 8 continue service, 0x40 how to play), copied from the saved ones
  (0x8C189129 on) by 0x8C0D9F10.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | with no coin the title comes up by itself; a new coin in after every Start, through continues and rematches (twelve Starts in 30,000 frames of two players, ten matches; four in 24,000 of one player continuing). Off: three real coins, three Starts, and none taken with the credits at 0 |
| Straight to the title | the warning gone at once (its countdown cut), the title about frame 160 instead of 1016 |
| Two players | player 2 joins on the how-to-play screens; both choose; the match, its winner's screen and the next opponent |
| Training session | from Start to the match with one button pressed again and again: both teams, both leaders, both orders; the choice screens' clocks stand |
| Start over | all six places (middle, both corners, sides swapped) in pictures |
| Health, clock, gauges | 99 on the clock, the bars full again a second and a half after the last hit, three power stocks and both skill stocks kept |
| Combo readout | a standing A 4, a C 6, a crouching D 13 against Benimaru (112 a full bar) |
| The dummy | tools/check_dummy.py: every line; guards: eighteen of Ash's attacks (standing, crouching, jumping, his overhead 6A) all guarded, with "Standing only" and "Crouching only" let through as the game's rules have it |
| Answers | a button and a recording both out on the first free frame after a hit |
| Played by the game | player 2's side walks, jumps, attacks from the frame the row says so and stops when it says otherwise; attacking 10-20% of the time at level 1, 42-61% at levels 4 to 8, against random play |
| Throw escapes, rolls, stun | Ash's C and D throws got out of the frame after they catch (condition 0x190 or 0x191, then 0x120), each only with its own button, within some ten frames; his crouching D's knock-down rolled out of as it lands (0x126); dizzy 300 frames alone, 61 with the dummy mashing |
| Hit boxes | on the bodies, the attacks and Ash's fireball, over the picture they belong to (tested against a jump: one picture behind, runtime/shown_boxes.h); the list the game tests is counted as the game is done with it (0x8C0B27E0) |
| Frame data | Ash's standing C against Benimaru: startup 6, active 2, recovery 16, +3 on hit; his crouching D 12, 4, 16. Not compared with published tables |
| Stage row | all nine, each named by the game's own NEXT STAGE screen |
| Board page | each row in the game's copy of its settings and back; the how-to-play screens gone with it off; English in the how-to-play screens and the winner's words |
| Widescreen | matches 16:9 with both HUD modes: the entrance, READY, GO, a super's flash, the KO's darkening, WINNER; both ends of the Ruins (the picture stops where the stage does, still while the view moves); other stages only in the middle; the other screens 4:3. The frame hashes the same with it on and off |
| Match replays | a two-player match kept and played back: 6,744 frames in step, and in step again after seeking and a side taken over and given back |
| Hidden characters | left of Ash on the character select: Gai, Hayate, Adelheid, Silber, Jazu, Shion and Magaki; Gai and Magaki in a match. The row's choices (All, Without Shion and Magaki, Only Shion and Magaki): the cursor taken through each one's page, and a team from it into a match |
| Rollback | --rollback-test 4 the same hashes as a plain run: a match, and training sessions with the dummy guarding, answering, replaying and played by the game |

## The model viewer (src/model.cpp)

The launcher's Model viewer: the 40 characters (the hidden ones too), the 9 stages of training, and every animation in
the character's file.

- A character's file begins with a count (1024) and a table of actions (581 to 637 distinct ones; the numbers not used
  repeat another's records and are left out). A record is what one frame shows: its time, its flags (0x40 and 0x80: the
  record after it is an earlier one or itself), then blocks, boxes and two handlers, so its size is worked out as the
  game's reader does (src/records.h). Checked on Ash's file: all 581 walk exactly onto other animations' starts.
- The stepper (0x8C0829AC, part of the object from +0x268) reads the next record when its counter reaches the time of the
  one shown: an animation's frame is its record's offset put there, with no action pending.
- Standing is action 0's first record put in place. (Asked for as an action it was not always taken, and a walk shown
  before went on walking the fighter to the stage's end.)
- Records set the fighter going: while one is shown it is held in the middle of the stage, on the ground, with no speed.
- The second player is put under the ground where the first stands, with no boxes: the camera stays on player 1, nothing
  of either's touches the other, and neither it nor its shadow is in the picture.
- The picture: fighters and their shadows are 4-bit textures, player 1's in palette banks under 20 (player 2's from 20);
  the shadows are the black ones; the HUD is at 14.5 and nearer in depth; the stage is 6-bit and 8-bit textures.
- Seen: the viewer's picture against the game's own from the same save state, on all 9 stages at the middle and both
  ends: everything but the HUD and the second player is there (the passing car of the Italian street differs by a frame
  or so of its own movement).
- Some records have nothing to draw (the fighter out of sight): Ash's actions 63 and 901, another's 180 and 188.

## Not there yet

- Counter hits, a "Guards" choice of the game's own (Saving Shift, guard cancels): not looked at.
- The words over a match that are at the world's depths (none seen so far) would move with the stage at its ends in widescreen.
- The hit boxes in the wide picture at a stage's end, where the picture is moved over: worked out, not seen.
- Throws have no boxes in the game: no Throw boxes row.

The model viewer's check: Two to six animations a character have nothing drawn (`EMPTY=6`): eight of them, of five characters, were put beside the game's own picture of the same moment, as empty there.

Not in the viewer: the ring and sparks of the flash before a super move. The stage goes black there as in the game (three such moments
compared, two in NeoGeo Battle Coliseum and one in The King of Fighters XI).
