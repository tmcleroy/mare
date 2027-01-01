# NeoGeo Battle Coliseum (Atomiswave, set ngbc): progress

SNK Playmore's 2005 tag fighter (the date in the program: 25 June 2005), on Sammy's Atomiswave.

## State (2026-12-24)

- The set: MAME's `ngbc` (the English dump), every file's CRC and SHA-1 as MAME's `dc_atomiswave.cpp` lists them. The cart is
  The King of Fighters XI's kind (FMEM/MROM, 0x14000000 bytes of ROM space with gaps). Its key is worked out at load as for
  the other Atomiswave games; nothing in the toolkit needed changing.
- Boots in C++ with no BIOS code run: a black screen for some 1,000 frames, the AW-NET, SEGA and ADX logos, SNK Playmore's,
  the opening, the title, the attract show; the how-to-play screens, the character select, the order's choice, the matches,
  the winner's screen, the next opponent, the continue screen, the game over.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer); nobody has played it, listened to it, or seen it in a window or with the
  GPU renderer: the readouts, the hit boxes and the wide picture there are still to be looked at.

- CPU: translated (block_list: 30,404 blocks, from the attract loop, the test menu, games against the computer to their
  end, two-player games, and training sessions with each of the forty characters). Held-out random runs, blocks
  interpreted: a two-player game of 22,000 frames 739 of 5.1 billion, games against the computer of 24,000 and 40,000
  frames 8 of 5.3 billion and 8,140 of 9.2 billion, training 13 of 3.4 billion, training with the computer playing player 2
  6,297 of 3.4 billion (10 of 2.7 billion in another), one player continuing and two playing again and again 235 and 342 of
  5 billion, the attract show none. Short runs miss much of the game: a two-player game's later screens and the
  last matches came only from runs of 20,000 frames and more, health kept. The second round's rows brought 361 more
  (2026-12-24: a first run of 12,000 frames with them had 13 million of 2.6 billion interpreted, the computer playing player
  2 on Neo-Dio's stage; twelve runs of 30,000 to 60,000 frames after, on eight stages and in whole games, at most 57 million of
  5.7 billion, on Goodman's, and under 73,000 in the rest, all now in the list).
- Checks (2026-12-23): tools/check.sh 22,000 frames of a game against the computer, 5,000 of two players and 4,500 of a
  training session (the dummy guarding; the computer playing it) the same, none or one block interpreted; --state-test
  6000:6300 in a two-player match and 5000:5300 in a training session the same after loading; --rollback-test 4 over 5,000
  frames of two players, of a training session, and of one recording and replaying with the Coin keys, the same hashes;
  tools/check_online.sh 5,000 frames the same on both sides; tools/check_dummy.py every line.
- --rollback-test with --feature-at differs from the frame a row is switched on: the headless runner runs the frames before
  it again with the row already switched. With the changes put back by frame (tried, not kept) the hashes are the same.

## The engine is The King of Fighters XI's

Both programs were laid side by side: runs of twelve instructions, with the addresses they load left out, that are in each
program once. 285,873 of the 753,664 half words looked at are the same in both, and what each loads at
the same place gives this game's address for one of that game's: the scene, the teams' records, the view, the clock, the
computer's levels, the developers' switches, the objects tested for hits, a character's file. So most of src/ngbc.h began as
kofxi.h's, and each was then seen in this game's own runs. What is not the same:

- A team's record is 0x1B0 bytes (0x1F8 there) with two members of 0x1C bytes each (three of 0x20); a full bar is 224 (112).
- STATUS1 and STATUS2 are at +0x494 and +0x498 of a fighter's object, its attack's guard at +0x278, its next frame at +0x260
  and its boxes at +0x318, in another order (the kind, across, up, half the width, half the height).
- The stage's middle is 0 (the left edge there), the ground 218; the view's middle goes from -443 to 443.
- Between two players a team loses when both its fighters are down (the second comes in when the first falls). Against the
  computer, in the one game logged to its end, player 1 lost with its first (2026-12-24: this said one knock-out for both).

## Facts found

All in src/ngbc.h, each with how it was found. Besides:

- **The black screen at the start** is the game asking its serial port (the card reader and network unit of an AW-NET
  cabinet) fifteen times, a second each (0x8C11A478 waits for a byte or its time out; 0x8C1185C4 starts it). A board without the
  unit does the same. "Straight to the title" makes each try begin long ago.
- **The developers' debug pages are still in the program**: a table of 64 switches at 0x8C159EC4 (16 bytes each: which word,
  the bit, the name's address, a colour) for two words of 32 bits at 0x8C4395D0. Where some are tested: Time Stop 0x8C0B8C74
  and 0x8C0BAFF2 (the choice screens' clocks, not the match's), S Max 0x8C086BC6 (the double assault's wait), P Max
  0x8C0C0CEE (the power gauge: 111, three stocks of 37), P Recovery 0x8C0C0CD6, AUTO CHR OFF 0x8C086BAA, Rect 0x8C09D74A
  and others, the six hidden characters for each player 0x8C0B5B90. MUTEKI, No Life and Undead are tested nowhere.
- **The hidden characters** are locked by a mask of 64 bits for each player (0x8C43C75C, a bit a character: 0x8C0A4E5C tests,
  0x8C0A4EBE locks, 0x8C0A4F06 unlocks): 27 Mars People, 28 Shishioh, 30 Athena, 34 Neo-Dio, 36 Mizuchi, 39 Goodman. A date
  (0x8C15BDA0, from the board's clock) unlocks Mars People and Athena, an AW card the others.
- **The match's clock** counts at 0x8C0BF7D0: frames (0x8C3408FC) from the word at 0x8C43C71C, then seconds (0x8C3408FA).
- **The double assault**: the partner is ready once 1,200 frames have gone by since the match's start or a tag (the team's
  +0x2A); it cannot take part again for some 760 frames after one (+0x2C, a word a member). A quarter circle forward and E.
- **A frame's times** in the object's words are The King of Fighters XI's: CONDITION under 0x27 standing, walking, crouching
  and jumping, 0x27-0x36 guarding, 0x57 waiting off the screen, 0x58 on attacking, 0x150 reeling.
- The board's game settings while it runs, for the Board page: 0x8C43C708 (play time, difficulty, one always 1, versus limit,
  the language, the switches...), copied from the saved ones (0x8C1B2739 on) by 0x8C0F24E4.
- The stages, by the developers' names (0x8C141E04): CASTLE, KURUKURU, KOM, ANTENNA, LAST RESORT, PLANET, COLUMN, IMAGE, each
  twice, then MIZUCHI, NEO-DEO, SHISHIOH and LAST BOSS.
- **Characters cannot be changed in memory on the way to a match** (as games/kofxi's explore recipe does): the game stops for
  good as the match loads, in a loop of its own at 0x8C0A5086, and the run looks well translated (nothing interpreted) though
  it does nothing. Chosen on the select screen the same characters play; so tools/explore.sh's "cast" chooses them there.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | with no coin the title comes up by itself; the credits back at 3 after every Start, past the third (four Starts in 30,000 frames of two players). Off: three real coins, three Starts, 0 left |
| Straight to the title | the title about frame 160 instead of 5500 (the black screen's 900 frames, the logos and the opening) |
| Two players | player 2 joins on the how-to-play screens; both choose; a knock-out, the winner's screen and the next opponent; the time running out with one side ahead (it wins) and level (a tie: the game ends for both) |
| Training session | from Start to the match with one button pressed again and again: both teams, both orders; the choice screens' clocks stand |
| Start over | all six places (middle, both corners, sides swapped) in pictures |
| Health, clock, gauges | the clock standing at 160, the bars full again a second and a half after the last hit, three stocks kept |
| Tag and double assault | E tags; a quarter circle forward and E is the double assault, again 280 frames after the last with "Double assault ready" (1,200 frames without); a dummy guarding it is not hit |
| Combo readout, input display | their lines printed (NAOMICOMP_PRINT_HUD): a weak punch 6, 2 of them for good and 4 that come back |
| The dummy | tools/check_dummy.py: every line; a recording with a tag in it replayed, the other partner each time |
| Guards | 25 of Yuki's attacks from close by, each after a Start over (standing, crouching, forward, jumping at three heights, the double assault): none hits with "Always"; the four low ones hit with "Standing only", the jumping ones with "Crouching only"; those that reach hit a dummy that does not guard |
| Answers | a jump and each of the four buttons out on the frame after the first free one, after a hit; a jump after a guard |
| Played by the game | player 2's side taken over and given back on the frame the row says; attacking 24% of the time at level 1, 42% at 4, 40% at 8, against random play |
| Hidden characters | all six on the character select, by name, and each in a match |
| Every character | all forty chosen on the select screen and in a match, by explore's "cast" |

## The second round (2026-12-23, 24)

Widescreen, hit boxes, frame data, the stage row, the Board page, the dummy's throw escapes, rolls and what it does out of a
guard. They began as The King of Fighters XI's; each value was then tried in this game's own runs, and these were not the same:

| | The King of Fighters XI | here |
| --- | --- | --- |
| A throw | forward or back with C or D, close | C and D together ("BODY TOSS"); C and D together escapes it |
| Held by one | condition 0x190, 0x191 | 0x1B0 to 0x1B4 (then 0x149 on the ground); out of it 0x140 |
| Dizzy | condition 0x128, and a stun gauge | nobody ever is: the word stayed 224 through 36,000 frames, and put at 1 did nothing. No stun gauge, no mashing |
| The camera | flat | in depth, tipped, going back as the fighters part |
| The HUD's depths | | all others: in z the names and credits 17, the bars 11.00-11.02, the clock and the words that slide in 10.0-10.1 |

| Fact | How |
| --- | --- |
| The stage, 0x8C2BFD7C | each of the twenty held through a training session's match, all different, in pictures |
| The Board page | each row's byte in the game's copy, put back when the row is; the play times 60, 50, 40, 80, 70 frames to a second; the how-to-play screens in English and Spanish, and left out |
| The recovery roll, A and B | knocked down, the dummy lands in condition 0x146 and is free 19 frames sooner |
| The step (towards twice) and the change (E) out of a guard | the dummy does each; the partner comes in |
| Standing still at contact, 0x00800000 | both sides' STATUS2 through eight to thirteen frames of every hit |
| Frame data | Yuki's eight ground buttons, the first active frame counted by hand in the boxes: standing A 5, B 7, C 7, D 8, crouching A 5, B 5, C 8, D 10 |
| The guard gauge | down to 0 under pressure |
| What is thrown | every character's quarter circles with A, C and B, from two distances, the dummy standing and then guarding: 155 hit it standing; guarding, 134 are guarded, one that arrives 74 frames after its thrower was done among them, 21 do not reach it, and none hits |
| The hit boxes' places | the developers' "Rect" switch (0x8C4395D0, bit 0x800) draws the game's own rectangles in its picture: at rest, at both ends, in a jump and with the camera going back, those worked out with the camera's matrix are the same to 0.04 of a column, two frames behind the memory (runtime/shown_boxes.h's 1) |

Widescreen's limits, seen in pictures of every stage walked from end to end:

- On Goodman's stage a piece of the wall is drawn only once the board's own picture nears it: up to 48 columns at a side
  stay black for about a second while the view moves (Neo-Dio's has a sliver of 12 for a moment). Drawing it sooner would mean
  writing in the game's memory, which widescreen must not (online play compares it). Mizuchi's right end is
  as dark on the board's own picture.
- The double assault's blue backdrop is made for the board's picture: some 57 columns at each side stay black while it shows.
- The stages have depth, so near an end the picture is moved over from twice as far off (video_wide_view's fourth number).

Seen besides (2026-12-24): free play through ten Starts in one run of 60,000 frames, each taking a credit and the count at 3 again
four frames later, continues and player 2 joining among them; two match replays played back in step, sought back and on,
a frame back, and a side taken over and given back.

## The model viewer (src/model.cpp)

The launcher's Model viewer: the 40 characters (the hidden ones too, with no unlocking), the 20 stages of training, and
every animation in the character's file.

- The animations are The King of Fighters XI's kind (games/kofxi/PROGRESS.md): a table of actions at the file's start,
  records read one after another (games/kofxi/src/records.h, the same sizes here: the handlers' tables return the same
  numbers), the stepper on the object from +0x260.
- Characters cannot be changed in memory on the way to a match, so they are chosen as a player does: on the select screen
  the character player 1's cursor is on (0x8C1B9758) is written and the button takes it; a team's block says how many it
  has taken (+5). The second pick is another character, not shown; player 2 takes whom its cursor is on.
- The second player is put under the ground where the first stands, with no boxes, as in kofxi.
- The picture: fighters and shadows are 4-bit textures, player 1's in palette banks under 20 (player 2's from 20), the
  shadows black; the HUD and the credits are at 9 and nearer; the stage is 8-bit. The camera is in depth, so where the
  fighter stands in the picture is by the game's matrix.
- Seen: hidden Athena chosen and shown; the viewer's picture against the game's own from the same save state on all 20
  stages (middle of the stage).
- Many records draw nothing: the game's own picture from the same state has no fighter either (seen for a few of
  character 0's). Some also flash the screen white, which the viewer shows as the game does.

## Not there yet

- Counter hits, a "Guards" choice of the game's own: not looked at.

The model viewer's check: Up to 17 animations a character have nothing drawn (`EMPTY=17`; Yuki the most): thirteen of them, of eight characters, were put beside the game's own picture of the same moment, twelve as empty there; Athena's A251 changes nothing, and the picture before it stays.

Not in the viewer: the ring and sparks of the flash before a super move. The stage goes black there as in the game (three such moments
compared, two in NeoGeo Battle Coliseum and one in The King of Fighters XI).
