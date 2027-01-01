# Virtua Fighter 4 Final Tuned (NAOMI 2 GD-ROM, set vf4tuned, Ver. B): progress

## The set

MAME's `vf4tuned` (GDS-0036F, Ver. B): `vf4tuned.zip` (the 317-0387-com PIC, CRC 8728aeaa) and the disc `vf4tuned/gds-0036f.chd` (SHA-1 68edece4239e5adfef9df143defb711ff2b4db72, as
MAME lists it). Final Tuned was chosen because it is the last and most
played version and the NAOMI 2 DIMM GD-ROM path Initial D uses loads it.

## The start

- **ERROR 14** ("DIMM BD FIRMWARE VERSION DOES NOT FULFILL THE GAME SPEC. REQUIRED VERSION 3.17"): the game asks the DIMM
  board what it is. Its code at 0x0C117BE0 reads the board's command register (0x5F703C): 0xFFFF there is no DIMM
  board, and the game takes the cart for a ROM board (0x5F7014 not 0xFFFF). The toolkit's board had every DIMM register
  read 0xFFFF, as the other DIMM games want. Now a game.cfg's `dimm_firmware = 3.17` has the registers answer as a
  board (machine/dimm.cpp) and the C++ boot writes the words its startup leaves in RAM at 0x0C01FC00 (its
  configuration, its version 0x03170264, its network settings), as the BIOS's boot would have them; the board also
  answers the test requests the game leaves at 0x0C01FC08, and fails every network command (no cable). Writing the
  version word alone, before each frame, was not enough (the game reads the register first).
- **The network check** (3,600 frames counted, then its result for 30 seconds): turned off in the program as the disc
  image is loaded (vf4.h kNetworkOff; romset.cpp now runs a game's cart patch for DIMM games too): the network
  library's start is told the network is off (0x0C07F42A, mov r4,r9 made mov #0,r9) and the result's wait is 1 frame
  (0x0C0206AC). From mr-finster's Virtua Fighter 4 Recomp (MIT), the words checked in a dump here. The title is up
  from about frame 650.
- **The picture's time**: the render-time model (machine/render_time.h, a Dreamcast's single PowerVR2 measured) makes
  a fight's scene on some stages 54 ms (76,000 triangles, ISP 49 ms), and the game, its frames that late, shows a black
  screen through the fight (stage 19, the scaffolding, from its first fought frame on; the dojo in the snow, 16, is
  drawn). With the old fixed 4 ms it is drawn. game.cfg's `render_time = fixed` takes 4 ms for this game only. The
  NAOMI 2 draws with two CLX2 chips, which the model does not know; even half the time is too long, so the model is off
  for these scenes for some other reason too. Open: a model that times them.
- **The hang on a white screen** (seen in training, random play, on the dusk stage, at about frame 1850): the game's
  assert at 0x0C14EC20 (r4 0: it sets the border colour and loops), from the queue of channel 2 requests at 0x0C14F3E0,
  whose pool (0x0C606FFC, 507 places, the count at +8) was empty: requests came faster than the channel's end
  (0x0C14F380) gave them back. Before it, the Elan had commands it did not know and a vertex list of 146 billion
  vertices: the fighters' shadows are opaque vertex lists sent while the TA's modifier volume list is open, and the
  Elan drew them as polygons (32-byte vertices) from their own list type, so the TA waited for a second half, took
  the next command as data, and the stream went wrong from there. The Elan now draws a list as the TA's open list
  takes it (machine/elan.cpp); the list's type counts only when no list is open. Interpreted blocks in that run: 2.99
  billion to 23,775 (3,600 frames), and the shadows are drawn. Initial D sends its car's shadow the same way (a
  3-vertex list into its volume lists).

- **Posts and walls in the ring** (MARE issue 2; stages 19, 20 and 21, the harbor, the cave and the temple at sunset): a
  frame sends the stage, then TA_LIST_CONT and the floor's mirror (512 x 256, its own projection) into the same
  parameter buffer, and renders each by itself: the region array of each render points at its own pass's tile lists
  (0x26A000 on for the mirror). Both passes were drawn in both renders. Each later pass now begins with a mark
  (machine/ta_passes.h), and a render leaves out the passes its region array does not point at. The render-time model still
  counts both, which may be part of why it gave these scenes 54 ms: not measured again.

## RAM (games/vf4/src/vf4.h, each with how it was found)

The credits (the game's credit state for the BIOS's coin library, 0x0C3E11D4), the mode and its step, who is at the
controls, the select's chosen bytes, the clock, the rounds won, the stage, each fighter's record (life, in a move and its
phase, reeling and whether the hit was taken), where each stands, and the camera. Several were first read in mr-finster's
recomp (its src/naomi2/vf4_patch.h, docs/play.md) and checked here; the rest were found here (dumps and per-frame logs
through a two-player start, the select, a punch that missed, one that hit and one guarded).

Buttons: 1 Punch, 2 Kick, 3 Guard (button 3 held by player 2 put it in its guard stance).

## How a hit is tested (found from a hit back, 2026-12-25)

A write watch over both fighters' work records (their +0x3C pointer) on the frame a punch landed. 0x0C072180 tests every
one of a fighter's 26 balls against every one of the other's, each swept from its place the frame before to its place now
(places 0x0C37CCCC +4 now, +8 before; how wide each is at +0x3F8), and leaves a bit for each that touched at +0x34 (the
attacker's +0x24 what its attacking balls touched). The balls a move attacks with are the bits at +0x18, from a table by the
move's limb (0x0C16653C). 0x0C06E600 then takes the hit, while the fighter's flags at +0x20 have 0x4000 and the other's do
not keep it from being hit. The task at 0x0C28EAA0, thought to be the attacks' collision before, is the cloth and hair's.
The camera's view is at 0x0C370D70, its width (45 degrees) and the picture's shape before it.

## Features

| Feature | State |
| --- | --- |
| Boots past ERROR 14 and the network check to the title | works |
| Free play (the credits kept at 9) | works: Start leaves the attract with no coin in |
| Two players, the select, a versus fight | works (headless runs: Goh against Brad, rounds fought) |
| Training session (Start: both players in, player 1 chooses both) | works headless: the select, then the fight with health and the clock held |
| Health refills, Infinite time, Clock runs | written; the health of a hit side seen held |
| Input display | works headless (P, K, G; forward and back as the side faces) |
| Combo readout | written, from the life and the hit-taken byte |
| Dummy: stands, crouches, evades (in Jumps' place: the game has no plain jump), record, replay, guards (the guard button), answers with a button | tools/check_dummy.py vf4 ok (2026-12-23): the recording's jumping kick (up and kick) taken off on its own frame in both replays; Evades 18 in ten seconds (up tapped each time the dummy is free, vf4.h kMoveEvadeIn); Crouches crouched out of an evade (down held as an evade ends circles, so the guard button with it until then); seen in pictures. Infinite time reads the clock again after a state is loaded (the check's own, mid-fight, ran out of time before). |
| Dummy: guard | works headless for the guard: with Always, six of player 1's moves (standing punch and kick, an elbow, a crouching punch, two low kicks) all guarded, the lows crouching (vf4.h kMoveHit); with Standing only, both low kicks hit |
| Dummy: played by the game | works headless, from the next fight: player 2 made not in while the match loads, and the game's computer plays it (it attacked and hit player 1; its fighter drawn as it should be). CPU difficulty holds the Board page's computer's level. A fight already on keeps whoever plays it |
| Frame data, frame meter, frame log | written from the phase byte; headless: Goh's standing punch 12 startup, 2 active, 13 recovery. Not checked against a published table; no hit freeze is told apart |
| Hit boxes | works headless (Goh against Brad, a training fight: punches, kicks, a knockdown, turned cameras): the 26 balls of each fighter the game tests, those a move attacks with red while it can hit; each a circle, two pictures behind the game (one stood away from the fighters as a hit pushed them apart). Throws are not shown |
| Start over in a corner, sides swapped | not done (the middle only) |
| Stage row | not done. The numbers to offer are the game's own: its table at 0x0C299A24 (24 entries of 8 bytes: flags, then the stage) has 0-5, 11, 16, 17 and 19-23 with bits 1 and 2 (bit 2: the ones its random pick, 0x0C04D000, draws from), and 14 with bits 1 and 4. 6-10, 12, 15 and 18 have no flags, 13 is not in it: put in by hand, most have no arena, and 15 and 18 a broken picture. 16 is the dojo, 19 the scaffolding; the rest not named |
| Widescreen | works headless in fights (the dojo, the rooftop: the stage goes on past the edges); the HUD stays in the 4:3 middle; menus and the select drawn 4:3. Other stages not looked at |
| The Board page (the game's own settings) | works headless: the time limit and life against the computer changed the next fight (60 s, 241 life); the battery RAM's record kept the board's own values. The rest of the rows written, not each seen |
| Card and network icons in the corners | Board > Card and network icons Off takes them away (seen) |
| Save states, rollback, online | checked on the Air: state test the same after loading; rollback 7 (versus) and 4 (training) the same; tools/check_online.sh 1500 frames the same on both sides (98 rollbacks); check.sh recipe and training 3600 frames the same |

## Speed: tried, and gained nothing

- The game's thread making vertex lists itself where it would wait for the Elan's thread (2026-12-28, branch
  lists-two-makers, not merged). In a fight on the reflecting stages the game's thread waits 4.5 to 5 ms a frame for the
  Elan's thread, some 200 times, so it looked like 5 ms to be had. Measured on an i7-7700K (Windows, Enhanced, runs in the
  order old, new, new, old; the mean of the fight's frames 5,163 to 7,263): 29.9 and 30.8 ms before, 29.8 and 30.4 after,
  no more than two runs of the same program differ. The waits fell to 35 and the time in them, now with the lists made
  there, to 2.6 to 2.8 ms, but the game's own program went from 7.1 to 8.5. Why is not measured; the likely cause is the
  lists' data pushing the game's out of the core's cache. A wait for another thread is not time to be had by doing that
  thread's work here: making the lists cost less might be, or needing fewer of them.

## Speed: where it was left

Stopped on 2026-12-28: left as it is. A fight frame on the reflecting stages took about 27.7 ms
on the i7-7700K with a polygon's colours worked out late (29.6 before). Written and not finished: branch shade-together (a polygon's pixels in a
tile coloured together), exact on made-up scenes, never timed nor run in a game.

## Shelved: the reflection drawn by the graphics card

Thought through on 2026-12-28, nothing written. It would be an option, off by default: the card draws the reflection for showing,
in the same frame, and the board's memory still gets the processor's exact picture, but only when something could see it. Until then
its scene is owed; a new reflection over the same place drops the old one undrawn.

- What can see those bytes: the game's CPU or a DMA reading video memory, a write over part of them, a scan-out from there, another
  picture the processor makes with them as a texture, a saved state, a hash. A write to a texture or palette the owed scene uses has
  to force the drawing too. Whether the game reads its reflection back is not known: count that first.
- Online play, rollback and run-ahead keep a state every frame: off there, or states carry the owed scene (some 2.3 MB).
- To the eye: small differences inside the mirror (edges, filtering, fog, shadows, the order of see-through things). Not exact.
- Why not: the game's thread alone needs about 15 of a frame's 16.7 ms on the i7-7700K, and the card's lists for the reflection have to
  be made on some thread as well. Not exact, off in the modes above, and still no sure 60.

## Next

- Throws for the dummy (throw escapes), and guarding throws.
- Played by the game at once (now from the next fight).
- The stage row and the corner starts.
- The render-time model for NAOMI 2 scenes.
