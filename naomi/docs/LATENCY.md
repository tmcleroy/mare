# Input lag

## Where the frames go

Border Down, Ikaruga and Under Defeat take 5 frames from the stick to the picture (the Input lag readout, five tries
agreeing in each). Border Down's, seen by running the board twice from one state, with and without the press, and
comparing its memory, its drawing and its display each frame (2026-12-25):

| Frame | What happens |
| --- | --- |
| 1 | The I/O board reads the switches as the game polls it. Its firmware answers a poll with the reading before, so the game does not have this one yet ([NATIVE.md](NATIVE.md), the 0x15 poll) |
| 2 | The next poll brings the reading into the game's memory, after the game has begun this frame's work |
| 3 | The game moves the ship and makes the picture's lists |
| 4 | The graphics chip draws them: started as the frame begins, done about 6 to 8 ms into it |
| 5 | The display is turned to the finished picture at the vertical blank |

Psyvariar 2 takes 7: the picture first differs in the seventh frame, counted from two headless runs with the press and
without, not with the readout. Trizeal takes 6, counted the same way. Where their frames more go was not traced.

Marvel vs. Capcom 2 and Capcom vs. SNK 2 take 4 (five tries agreeing in each, 2026-12-26).

Senko no Ronde takes 5 in a match, and 4, 3, 3 and 1 with the options below as in the table at the end: each counted from
two runs of the game's window, with a press and without, by the first picture shown that differs.

These are the board model's and the game's own steps; the port adds no frame to them. No NAOMI board has been measured
here, so this is not proof that a cabinet's count is the same.

## One frame less

`one_frame_less` (Game > Input latency, off by default): at the end of frame 4 the picture is done and only waits for
the vertical blank, so it is shown then. Nothing is run ahead or put back, and the game is not touched: only the frame
buffer the window takes its picture from differs (`GpuRenderer::ShownBuffer`). It rests while hit boxes are shown, which
are placed over the picture the display has come to. Online it is each player's own.

A game has it once it says `Game::pictureWaits`. Before that is set, `tools/check_one_frame_less.sh` must pass in play:
every picture shown with it on is the next one shown with it off, pixel for pixel, and the game's memory is the same.

| Game | Pictures that are the board's next | Shown sooner still | Wrong | Lag |
| --- | --- | --- | --- | --- |
| Border Down | 3,530 of 3,598 | 68 | 0 | 5 to 4 frames |
| Ikaruga | 2,598 of 2,598 | 0 | 0 | 5 to 4 frames |
| Under Defeat | 1,298 of 1,298 | 0 | 0 | 5 to 4 frames |
| Psyvariar 2 | 973 of 998 | 25 | 0 | 7 to 6 frames |
| Senko no Ronde | 2,090 of 2,098 | 8 | 0 | 5 to 4 frames |
| Trizeal | 1,598 of 1,598 | 0 | 0 | 6 to 5 frames |
| Marvel vs. Capcom 2 | 1,073 of 1,073 | 0 | 0 | 4 to 3 frames |
| Capcom vs. SNK 2 | 1,073 of 1,073 | 0 | 0 | 4 to 3 frames |

(Sooner still: the board's own pictures too, where the display took more than a frame to come to them.)

## Draw at once

`draw_at_once` (same page, off by default): the picture's lists are complete as frame 3 ends, and the game starts the
graphics chip on them 0.02 to 0.04 ms into frame 4. So as each frame ends the board is kept, run on until that start
(`Naomi::RunToRender`, half a millisecond at most), and put back, as run-ahead does with whole frames; the picture is drawn
and shown then, two frames before the display comes to it. The game itself is not touched, and its own drawing of the same
picture, as the next frame begins, is left out (`drawnAhead` in port/main.cpp). Where a slowed frame has nothing ready, the
last picture stays up. It holds One frame less in it, rests while hit boxes are shown, and online is each player's own.

A game has it once it says `Game::listsWait`; the check is One frame less's, with `FEATURE=draw_at_once`:

| Game | Pictures two frames sooner | Sooner still | One frame sooner | Wrong |
| --- | --- | --- | --- | --- |
| Border Down | 2,029 of 2,097 | 68 | 0 | 0 |
| Ikaruga | 2,095 of 2,097 | 0 | 2 (as it loads) | 0 |
| Under Defeat | 697 of 697 | 0 | 0 | 0 |
| Psyvariar 2 | 972 of 997 | 25 | 0 | 0 |
| Senko no Ronde | 2,089 of 2,097 | 8 | 0 | 0 |
| Trizeal | 1,397 of 1,397 | 0 | 0 | 0 |
| Marvel vs. Capcom 2 | 1,072 of 1,072 | 0 | 0 | 0 |
| Capcom vs. SNK 2 | 1,072 of 1,072 | 0 | 0 | 0 |

## Newest controls

`newest_controls` (same page, off by default) takes frames 1 and 2. These games read each frame's controls from the reply
to the poll of the frame before, 0.06 to 0.19 ms into the frame, and that reply holds the reading of the poll before it. As
each frame begins, that reply, still in RAM, is given the controls as they are now: the I/O board is asked the same thing
again and its answer put in the old one's place (`Naomi::RefreshControls`, `MieNative::Refresh`). It changes when the game
sees a press, so in a match both sides have it as the host does, and a match replay keeps it.

A game has it once it says `Game::controlsWait` and its `beforeFrame` calls `FreshControls`. Its check,
`tools/check_newest_controls.sh`: the same play with it off, and with it on and every press two frames later (`SHIFT`), must be the
same game. In all five every picture drawn was the same (1,840 in Border Down, 1,994 in Ikaruga, 1,768 in Under Defeat, 2,006 in
Psyvariar 2, 2,166 in Trizeal, 6,004 in Senko no Ronde)
and so was all of main RAM. (Without Straight to the title in Ikaruga: that watches the game and presses Start itself, so
its press too comes two frames sooner.)

Many games gain one frame, not two (`Game::controlsWait` says which). They take their controls from a poll's reply as soon as
it is there, within the same frame, so by the time a frame begins that reply has been used. For them the next reply is made
fresh: when the poll comes, the answer the I/O board had made a frame before is made again from the controls as they are
(`MieNative::FreshReply`). Both are done in every game that has the option. The check is run with `SHIFT=1` for these.

The Atomiswave's games don't have it. With it on, the check failed in each one tried, with one frame and with two; they get their
controls some other way. The Typing of the Dead is played on keyboards, which it does not touch.

## Every game

Initial D has no Draw at once: in a race it showed one wrong picture in two runs of three, at another frame when the same run was
repeated. Why was not found.

Each run was looked at to be in play (2026-12-26): the pictures shown sooner of those compared, and by how much Newest controls has
a press sooner with every picture and all of main RAM the same. A slowed picture can come sooner still; none came later. The
lag itself was counted only in the games named at the top and below: these runs prove how many frames less, not how many are left.

| Game | One frame less | Draw at once | Newest controls |
| --- | --- | --- | --- |
| Akatsuki Blitzkampf | 898 of 898 | 897 of 897 | 2 frames (5,071 pictures) |
| Border Down | 898 of 898 | 897 of 897 | 2 frames (4,029 pictures) |
| Cannon Spike | 898 of 898 | 897 of 897 | 1 frame (3,523 pictures) |
| Capcom vs. SNK 2 | 898 of 898 | 897 of 897 | 1 frame (3,711 pictures) |
| Capcom vs. SNK 2 (Japan) | 898 of 898 | 897 of 897 | 1 frame (3,711 pictures) |
| Crazy Taxi | 1198 of 1198 | 1197 of 1197 | 1 frame (4,259 pictures) |
| Dead or Alive 2 Millennium | 898 of 898 | 897 of 897 | 1 frame (3,225 pictures) |
| Dolphin Blue | 898 of 898 | 897 of 897 | no |
| Fist of the North Star | 898 of 898 | 897 of 897 | no |
| Guilty Gear Isuka | 898 of 898 | 897 of 897 | no |
| Guilty Gear XX | 898 of 898 | 897 of 897 | 1 frame (3,563 pictures) |
| Guilty Gear XX Accent Core | 880 of 898, 18 sooner still | 880 of 897, 17 sooner still | 1 frame (4,039 pictures) |
| Ikaruga | 892 of 898, 6 sooner still | 891 of 897, 6 sooner still | 2 frames (4,088 pictures) |
| Initial D | 898 of 898 | no | 1 frame (7,219 pictures) |
| Lupin the Third: The Shooting | 900 of 900 | 899 of 899 | 1 frame (2,754 pictures) |
| Marvel vs. Capcom 2 | 898 of 898 | 897 of 897 | 1 frame (3,745 pictures) |
| Melty Blood Actress Again | 1198 of 1198 | 1197 of 1197 | 2 frames (4,400 pictures) |
| Metal Slug 6 | 898 of 898 | 897 of 897 | no |
| NeoGeo Battle Coliseum | 898 of 898 | 897 of 897 | no |
| Power Stone 2 | 898 of 898 | 897 of 897 | 1 frame (8,495 pictures) |
| Project Justice | 898 of 898 | 897 of 897 | 1 frame (8,669 pictures) |
| Psyvariar 2 | 898 of 898 | 897 of 897 | 2 frames (3,672 pictures) |
| Samurai Shodown VI | 898 of 898 | 897 of 897 | no |
| Senko no Ronde | 898 of 898 | 897 of 897 | 2 frames (5,912 pictures) |
| Street Fighter Zero 3 Upper | 898 of 898 | 897 of 897 | 2 frames (5,100 pictures) |
| The House of the Dead 2 | 398 of 398 | 397 of 397 | 1 frame (2,937 pictures) |
| The King of Fighters Neowave | 886 of 898, 12 sooner still | 885 of 897, 12 sooner still | no |
| The King of Fighters XI | 898 of 898 | 897 of 897 | no |
| The Rumble Fish | 898 of 898 | 897 of 897 | no |
| The Rumble Fish 2 | 897 of 898, 1 sooner still | 896 of 897, 1 sooner still | no |
| The Typing of the Dead | 898 of 898 | 897 of 897 | no |
| Trizeal | 685 of 898, 213 sooner still | 684 of 897, 213 sooner still | 2 frames (2,887 pictures) |
| Under Defeat | 729 of 898, 169 sooner still | 728 of 897, 169 sooner still | 2 frames (3,643 pictures) |
| Virtua Fighter 4 Final Tuned | 893 of 898, 5 sooner still | 892 of 897, 5 sooner still | 1 frame (3,671 pictures) |
| Virtua Tennis 2 | 898 of 898 | 897 of 897 | 1 frame (5,209 pictures) |
| Zombie Revenge | 898 of 898 | 897 of 897 | 1 frame (4,908 pictures) |

## Together

The Input lag readout's count, frames from the press to the picture:

| On | Frames |
| --- | --- |
| Nothing | 5 |
| One frame less | 4 |
| Draw at once, or Newest controls | 3 |
| Newest controls and One frame less | 2 |
| Newest controls and Draw at once | 1 |

One is the least there is: the frame that has the press is the one that shows it, and Run-ahead has nothing left to take.
Marvel vs. Capcom 2 and Capcom vs. SNK 2 start from 4: One frame less makes it 3, Draw at once 2, and Newest
controls takes one more (by its check; not counted with the readout).

The count is of the board's frames; the port's own time comes on top (the readout gives it, and Early frame shortens it).

## Where a computer can't keep up

What the player chose is never changed for them: One frame less, Draw at once, a chosen Exact picture and a chosen number of Run-ahead stay on
(the maintainer's decision, 2026-12-29). Only what is named so adapts: Accuracy's Automatic goes from Exact to Fast, by `../frontend/auto_early.h`,
and Run-ahead's Auto by `port/auto_ahead.h`.

What each costs in Dead or Alive 2 (a Steam Machine, 2026-12-29: the same recorded fight, 5,200 frames, one run each; the port's time a
frame in ms, median and 95th percentile, and frames over the board's 16.7 ms a minute. With Fast and none on, all of them came in the first 20 seconds, as the fight loads):

| On | Exact | Fast |
| --- | --- | --- |
| None | 14.6, 17.5, 339 (again: 14.7, 18.0, 397) | 9.3, 12.3, 38 |
| One frame less | 14.7, 18.0, 429 | 9.1, 12.2, 42 |
| Draw at once | 19.6, 23.1, 3,483 | 12.3, 15.6, 67 |
| Newest controls | 14.4, 17.6, 366 | 9.2, 12.1, 35 |
| Input lag readout | 14.8, 18.5, 464 | 9.1, 12.8, 75 |
| Rewind | not run | 9.2, 12.3, 31 |

Automatic went to Fast at frame 167 with none on, and 153 with all but Rewind and Run-ahead.

Draw at once has the game stand still until the picture's lists are made and drawn (`GpuRenderer::MakeLists`, on a thread of its
own), as it is shown right after. Rewind's copy of the frame is made in that time, from the state Draw at once or Run-ahead has kept.

`tools/lag_play.py` measures what these options cost in play, each way from one saved moment with the same presses.

The lag search runs one frame of a try at a time, in the time left after a picture (none left: it waits).

## Run-ahead

`run_ahead` hides frames of the game's own lag by running the board past the frame shown and putting it back. The port's
per-frame features (a training session, its readouts, the dummy) are run for the game's own frames alone, so they count the
same with it. It rests while hit boxes are shown, and in the model viewer (as Draw at once and the search for the lag do):
the viewer keeps what it is doing outside the board, where putting the board back does not reach.

Online it is each player's own. The frames ahead run with the controls already known for them: this side's, read and held
back by the input delay, and the other side's as far as they have come. So it can hide the input delay as well as the game's
lag. The lag isn't searched for in a match (that stops the game for its frames), so a game says its own there:
`Game::lagFrames`, which only Marvel vs. Capcom 2 and Capcom vs. SNK 2 do; in the others it runs at most one frame ahead.

A chosen number always runs, but never past the game's own lag where the search has found it: the menu's row and game.log say so.

`tools/check_run_ahead.sh` proves it: the same play with it off and on, training aids on (`AIDS=`), or two copies playing each
other, one with it (`ONLINE=1`): every frame's hash the same.
