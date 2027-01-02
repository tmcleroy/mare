# Samurai Shodown VI (Atomiswave, set samsptk): progress

SNK Playmore's 2005 weapon fighter, in Japan Samurai Spirits Tenkaichi Kenkakuden (the date in the program: 5 August 2005),
on Sammy's Atomiswave.

## State (2026-12-23)

- The set: MAME's `samsptk`, every file's CRC and SHA-1 as MAME's `dc_atomiswave.cpp` lists them. The cart is The King of Fighters
  XI's kind (FMEM/MROM, 0x14000000 bytes of ROM space with gaps). Its key is worked out at load as for the other Atomiswave
  games; nothing in the toolkit needed changing.
- Boots in C++ with no BIOS code run: the warning, SNK Playmore's logo, the opening, the title, the attract show; the
  character select, the spirit select, the map with the opponent's words, the matches, the next opponent.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless (the software renderer), and in the game program with its window hidden (the GPU renderer, Resolution 1x and 3x, widescreen in
  both its ways, several stages from end to end). Nobody has played it or listened to it.
- Drawn by the GPU at 3x, against the board's own picture, two moments on every stage: at most 2,102 of 410,000 pixels off (the theater drawn smaller), in
  one-pixel lines along the edges of the stage's tiles. Why the two ways of drawing differ there is not known.

- Its 1/w goes to 4e30, and some graphics cards lost every piece past some 1e19 (a player's picture, Direct3D 12: on the harbor only the sky, the water, the
  shores and the far ship, which stop at 3.3e18; the rocks at 2.4e24 and all nearer were gone). Since 2027-01-01 each triangle's w is a part of its
  nearest corner's (video/shaders/pvr.vert). An M4 and an R9 380X never showed the fault.
- CPU: translated (block_list: 34,990 blocks, from the attract loop, the test menu, games against the computer to the last matches,
  two-player games, in Japanese and in English, and training sessions with each of the forty-two characters, as a player and as the computer's, on
  every stage, the dummy guarding and answering in some). Held-out random runs of 16,000 frames, twelve of them (against the computer, two
  players, training with the dummy left alone, guarding and played by the game, eighteen characters): at most 197 of some 3.7 billion blocks interpreted.
- Checks (2026-12-24, translated build): free play through 9 Starts alone and 11 with player 2 joining, none for the coins without it; check.sh;
  state tests with two players and in training; clock and health held after a state load and with a rollback every frame; rollback in versus,
  in three kinds of training and with the Board page's rows; the same frames with widescreen off and in both its ways, the readouts and the boxes
  on; two match replays played back in step; check_online for 5,000 frames; check_dummy. In the first round also a first-to-3 set online (four
  matches, 56,506 frames, the same on both sides).

## The engine is its own

The program was laid beside The King of Fighters XI's (two days younger) and NeoGeo Battle Coliseum's: runs of twelve instructions, with the
addresses they load left out, that are in each program once. Only the libraries match (SEGA's, the sound's, the Atomiswave's coins and
settings: the credits' address came from there), and nothing of the game. So everything else was found in this game.

## Facts found

All in src/samsptk.h, each with how it was found. In short:

- **The developers' debug lines are still in the program** (`g_GameData.nWinPlayer = %d`, `Task_CS_Main()::g_nCS_SelectNo[0]`
  ...), with a routine for each that reads what it names: they gave the game's record of itself (0x8C2F7CE4: the kind of
  game first), the character select's and the spirit select's.
- The screen is the routine run each frame for it (a pointer at 0x8C2BA43C).
- The battle's record and the players' are taken from the heap once and kept (pointers at 0x8C18C594 and 0x8C18C59C, 0xF14
  bytes a player); a player's sprite is another record it points to.
- **What a player is doing** is four words: its stance, its state, the routine that works it (0: in its own hands), and
  whether that is its own doing (1) or a reaction (2). Found from fourteen attacks from close by, each against a
  player standing, holding back and holding down and back, then two throws, dashes, hops, a special, and 12,000 frames of random play.
- **An attack's height** is in its animation's frames, sixty bytes each, one after another: a bit for low and one for high.
  So it is read ahead, before the attack comes out. Yoshitora's kick, and his medium and strong slash and his kick crouching, are low; attacks from the
  air are high.
- **A throw** (medium and strong slash together) has the other three frames after it is pressed, and is only got out of by
  the other's own throw before that; nothing helps once caught. (Pressed two frames after: both let go. Every four frames from
  the catch on: nothing.)
- **A knock-down** is recovered from with the special button as it lands: 39 frames from landing to standing, 85 without.
- **What the game tests for hits**: a list of sprites, their number at 0x8C2F89D8 and pointers after it (0x8C05C704 puts one
  in, 0x8C05C872 tests two against each other), each with up to eight boxes by their numbers in its character's list, 16 bytes a box:
  a kind and two corners. What each kind does to each is a table (0x8C18F08C).
- **The six spirits** by their number, and what has been seen of each: 0 Rage (怒), 1 True (真), 2 Slash (斬), 3 Heaven (天), 4 Zero (零),
  5 Sword (剣, the first shown). The table at 0x8C1C0A90 (40 bytes each) has the most of the weapon gauge of each, 95 to 110, and what it is while raging.
  Heaven and Zero can use the full gauge up (a rage explosion, 3 after it); Zero has its State of Nothingness beside it.
- **The computer's player** can be put on either side at any moment of a round (a word of the player's, 0xA10). How well it plays it looks
  up each time it decides by the board's LEVEL (0x8C2BA2EE, 0 to 7) and by which match of the game it is in (0 to 8): between two
  players that is the first match's, the easiest, whatever the level, so "CPU difficulty" holds both.
- **On the frame a reaction ends a slash or a kick pressed is lost**: it is taken from the next one on, after a hit and after a guard
  alike (a jump or the special button is taken a frame sooner). The dummy's first answers were all lost to it.
- **The hidden characters**: Purple Nakoruru (42) has her own square on the character select, shown as the one at random while a byte of
  the board's saved settings is 1, as it is on a new board. Demon Gaoh (43), the last opponent, has every
  file a character has but no square. Chosen through a square of his own the game stops for good (why is not known);
  so he takes the place of who the random square picks, before the game loads the picture and calls the name: with Demon Gaoh put in
  only after that, as this did at first, the picture was that of the character picked, the port's doing and not the game's. The program has the names of eight more (Rasetsu Galford, Kim
  Ungche, the animals and Kuroko) past the end of the select screen's list, but the cart has no files for them.
- The board's settings while it runs are the bytes from 0x8C2BA2ED: continue, level, play time (60 or 90 seconds), rounds against
  the computer, rounds between players, versus limit, one coin versus (the test menu's order; 0x8C03B5C8 has a new board's).
- A leftover of a practice mode (a byte at 0x8C2F84BC, health that comes back, an infinite gauge) is in the program with no way into it.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | with no coin the title comes up by itself; a coin in after every Start: six in 40,000 frames of two players (both joining, then challengers), two in as many of one player |
| Straight to the title | the warning gone at once, the title by frame 300 instead of some 850 |
| Two players | player 2 joins on the character select; both choose their characters and spirits; two rounds of the match |
| Training session | from Start to the fight with one button pressed again and again: both characters, both spirits, the items' question; the choice screens' clocks stand |
| Start over | all six places (middle, both corners, sides swapped) in pictures |
| Health, clock | 60 on the clock, the bars full again a second and a half after the last hit |
| Rage | with each of the six spirits: raging from the fight's first frame and all the time; Heaven's and Zero's rage explosion had twice |
| Weapon gauge | six strong slashes: down to half without it, full again the frame after each with it |
| Combo readout, input display | their lines printed (NAOMICOMP_PRINT_HUD): a weak slash 7, two hits of a strong slash crouching 31; the presses and how long each was held |
| The dummy | tools/check_dummy.py: every line |
| Guards | twelve of Yoshitora's attacks, standing, crouching and jumping, each after a Start over: none hits with "Always"; the four low ones hit with "Standing only", the jumping ones with "Crouching only" (one reached nobody, and the standing weak slash goes over a crouching player) |
| Answers | a jump, each of the four buttons and a recording, after a hit and after a guard, all on the first frame that takes a button; the recording after a knock-down too, got up from as the game has it or recovered from |
| Throw techs | Yoshitora's throw of Yoshitora and Earthquake's of Nakoruru, both broken |
| Recovers | up 39 frames after landing from a throw |
| Played by the game | player 2 taken over and given back on the frame the row says; against the same random play it attacks 14% of the time at level 1, 25% at 7 and 31% at 8, hitting 8, 20 and 28 times in two minutes. Levels 1 to 5 are much alike |
| Hidden characters | both chosen on the character select, by name, with their own pictures, and each in a fight. Demon Gaoh's name is called as Gaoh's |

## The second round (2026-12-24): widescreen, hit boxes, frame data, the stage row, the Board page

| Feature | How it was seen (headless) |
| --- | --- |
| The Stage row | each of the twelve chosen, all different, in pictures. The game picks one of its first ten at random between two players (0x8C04F068); written only after that, as in the other games, nothing changed: the row takes the pick's place |
| The Board page | each row's byte in the game's copy, put back when the row is; the language on the spirit select and the map; 90 seconds on the clock; 1 and 5 rounds between players, 2 and 4 against the computer; a second player joining with no credit taken (one coin versus), and with one; the continue screen there and left out. The voice's and the level's bytes only |
| The hit boxes | in 24,000 frames of random play every one of the 117 times health went down there was an attack box over a body as it landed (three kinds of attack: with the two found first it was 90); 356 of 359 times such boxes met, a hit followed. In pictures at both ends, in a jump, and with the stage drawn smaller, the camera's foot is higher then: with the usual one the boxes were 80 lines too high |
| ... with their picture | a player's place changed in memory: the box and the picture move on the same frame |
| Frame data | Yoshitora's four buttons standing and crouching, hit and guarded, against the boxes' own frames: weak 5, medium 9, strong 15, kick 15; crouching 5, 6, 9, 6 |
| Widescreen | every stage in pictures, in the middle, at both ends, and at each with the stage drawn smallest; a two-player game of 12,000 frames through its rounds, the winner's screen, the map (4:3) and the next match |

What came from the other games and was not so here: the stage's number is only read, never obeyed, once written; the camera goes back as the players part, so
the view's width, the picture's scale and the foot of the camera all change (The King of Fighters XI's is flat, NeoGeo Battle
Coliseum's tipped); the HUD's depths are not fixed numbers but go by how much is drawn; nobody was dizzy in any run.

Widescreen's limits:

- With the stage drawn smallest the far backdrops are drawn up to 15% wider than they are, so they go by a little faster near the ends.
- On the night festival, at the left end with the stage smallest, a corner of the trees at the top right is missing: the game does not draw it.
- The castle's ground does not reach its wall at the right end: a dark wedge, on the board's own picture too.

## The model viewer (src/model.cpp)

The launcher's Model viewer: 42 characters (the program's list without 40 and 41, which have no files on the cart), the
12 stages, and every action of the character.

- A sprite is drawn from a frame of an action: the action (+0x24), the frame's number (+0x28) and a clock (+0x2C). The
  stepper (0x8C041E42) takes the next frame when the clock passes the frame's ticks (16 bits at +0x34 of its 60 bytes)
  and puts the picture up only when the number changes. An action's first frame and how many it has are in two tables a
  side (0x8C2CE5A4, 0x8C2CF5A4: 0x800 actions), the frames at a pointer a side (0x8C2D8DA4): found from the frame's
  lookup, 0x8C042544. To show a frame the one before is set with its time run out, then the clock is held far back.
- The character is written in player 1's record (0x8C2BA4FC) on the spirit select, whoever the cursor took; the stage is
  given to the random pick (0x8C04F068) and written there too.
- The second player is put under the picture where the first stands (the game sets it back on the ground after, but it
  is not drawn there; its shadow is, and is told by depth).
- The picture: fighters, the referee and what goes with them are 4-bit textures whose palette banks go by what is loaded,
  so they are told apart by depth: the referee (stage: not on a plain background), player 1's shadow, player 1, player
  2's shadow (hidden), then Nakoruru's hawk; the HUD nearest. The stage is 8-bit.

## Not there yet

- A weapon lost: seen in random play, not looked at on its own.
- The dummy's perfect guard (Sword), dodges and other actions of a spirit's own.
- Counter hits: the game says so itself ("COUNTER"); no row for them, not looked at.
- Being dizzy: not seen in any run, so there is no row for getting out of it.

The model viewer's check: Up to three animations a character have nothing drawn (`EMPTY=3`, characters 16 and 20): three were put beside the game's own picture of the same moment, as empty there.
