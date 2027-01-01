# The training mode, against cps2recomp's

The fullest training mode among these ports is [cps2recomp](https://github.com/tmcleroy/cps2recomp)'s, and Street Fighter Alpha 3's
in it: sf3comp and neogecomp have the same rows or fewer (sf3comp's parries are in Capcom vs. SNK 2's Guards here). This
page goes through what it has, row by row, and says whether Marvel vs. Capcom 2 (`mvsc2`), Capcom vs. SNK 2 (`cvs2`, and the Japanese
`cvs2mf`, which shares its code), Street Fighter Zero 3 Upper (`sfz3u`) and Project Justice (`pjustic`) have it too. The names, choices and words are cps2recomp's
wherever a row does the same thing.

Power Stone 2 (`pstone2`) has a smaller page, not in the tables: Start (both players in, each choosing a character),
every fighter's health kept (Health refills), the game's two computer fighters standing still so the players have the
battle to themselves, an input display and a damage readout. Its dummy stands, jumps, records and replays, or is played
by the game at a difficulty of your choice; the game has no guarding or crouching, so the page has no Guards row and
Dummy does no Crouches (a Crouches chosen before, or by the other side online, stands), and its answers after a hit
wait for a state of being hit not found yet. Its Hit boxes page has where each fighter can be hit (an upright cylinder),
their attacks (balls) and what else can hit: thrown things, shots, explosions. It has frame
data and the frame meter (games/pstone2/PROGRESS.md).

Dead or Alive 2 Millennium (`doa2m`) has a first page, not in the tables either: Start (both players in, each choosing
a character, then a fight with the clock and health kept), Health refills, Clock runs, an input display and a combo
readout (hits and damage), and Tag battle (the session's Start goes to Tag Battle: two fighters a side, Free, Punch and
Kick together tag). Its dummy stands, crouches, jumps, records and replays, guards (Free, standing: the game's
attacks' heights are not known), answers after a hit or a guard, and is played by the game (from the next Start: the
game's own fight against the computer). Frame data and the frame meter, and a Hit boxes page with what the game tests:
the parts of each fighter that can be hit (balls and rounded lengths) and an attack's balls (games/doa2m/PROGRESS.md).

Virtua Fighter 4 Final Tuned (`vf4`) has a smaller page too, not in the tables: Start (both players in, player 1
choosing both fighters), health and the clock kept (Health refills, Infinite time, Clock runs), an input display (P, K,
G), the combo readout, and frame data, the frame meter and the frame data log. Its dummy stands, crouches, evades, records
and replays, guards with the guard button (low attacks crouching) and answers with a button as its stun ends; Played by
the game gives player 2 to the computer from the next fight. VF4 has no plain jump: up tapped is an evade (a step into
or out of the screen) and up held evades again and again, circling; only jumping attacks (up and a button) leave the
ground. So Dummy does has Evades in Jumps' place (the same setting, by number: a Jumps saved or chosen online is
Evades here): the dummy taps up each time it can act. Its Hit boxes page has the balls the game tests around each fighter, the attacking ones red.
No corners or stage row yet (games/vf4/PROGRESS.md).

The King of Fighters XI (`kofxi`) has its page outside the tables too: Start (both players in; on each choice screen,
characters, leader and order, player 1 chooses for itself, then for player 2, with the screens' clocks held; in the order
screen A again takes the next member), Start over in the middle or a corner, sides swapped or not, the Stage (all nine),
Health refills (the waiting members too), Clock runs, Gauge refills, Skill stock refills, Infinite guard gauge, an input
display (A, C, E, B, D), the combo readout, the stun and guard gauges, frame data, its log and the frame meter. Its dummy
stands, crouches, jumps, records and replays, guards (standing against overheads and attacks from the air, crouching
against the rest: an attack's height is read a frame of its animation ahead), answers after a hit or a guard, escapes
throws, rolls away as it lands from a knock-down, mashes out of being dizzy, and is played by the game, at a difficulty of your choice, from the
moment the row says so. Its Hit boxes page has the body, the attacks and what is thrown; the game tests throws without a
box. No Counter hits row (games/kofxi/PROGRESS.md).

Guilty Gear Isuka (`ggisuka`) has the same Start (player 1 chooses for itself, then for player 2, with the select screen's clock
held), Start over, Stage (all ten), Health refills, Clock runs, Infinite tension, Infinite burst, input display, combo readout,
tension and burst in figures, frame data, its log and the frame meter. Its dummy stands, crouches, jumps, records and replays,
guards, recovers in the air, answers after a hit or a guard and is played by the game. In this game nobody turns round by
themselves: the dummy faces the way it was put until Start over puts it elsewhere. Its Hit boxes page has the body, the attacks and what is thrown
(games/ggisuka/PROGRESS.md).

Akatsuki Blitzkampf Ausf. Achse (`ausfache`) has the same Start (player 1 chooses for itself, then for player 2, with the
select screen's clock held), Start over, Stage (all thirteen), Health refills, Clock runs, Gauge refills (three stocks), Infinite
guard gauge, input display, combo readout, the guard and power gauges in figures, frame data, its log and the frame meter. Its
dummy stands, crouches, jumps, records and replays, guards, answers after a hit or a guard and is played by the game, at a
difficulty of your choice. Its Hit boxes page has the body, the attacks and what is thrown (games/ausfache/PROGRESS.md).

The King of Fighters Neowave (`kofnw`) has the same Start (on each choice screen, the mode, three characters and the order,
player 1 chooses for itself, then for player 2, with the screens' clocks held), Start over, Stage (all eight), Health
refills, Clock runs, Gauge refills (to what each side's mode holds), Infinite guard gauge, input display, combo readout,
stun and guard gauges, frame data, its log and the frame meter. Its dummy stands, crouches, jumps, records and replays,
guards, answers after a hit or a guard, escapes throws, rolls away as it lands, mashes out of being dizzy and is played by
the game, at a difficulty of your choice. Its Hit boxes page has the body, the attacks, what is thrown, how far a throw
reaches and the bodies that keep the two apart (games/kofnw/PROGRESS.md).

NeoGeo Battle Coliseum (`ngbc`) has its page outside the tables too: Start (both players in; player 1 chooses its two
characters, then player 2's, then on the order screen who starts for each, with the screens' clocks held), Start over in the
middle or a corner, sides swapped or not, the Stage (all twenty, the bosses' too), Health refills (the waiting partners too),
Clock runs, Gauge refills, Double assault ready, Infinite guard gauge, an input display (A, C, E, B, D), the combo readout,
the guard gauge, frame data, its log and the frame meter. Tagging and the double assault work as in a match, for both sides
(a recording has the dummy's). Its dummy stands, crouches, jumps, records and replays, guards (each attack by its height, the
partner's in a double assault too, and what is thrown for as long as it is out), steps or changes out of a guard, answers
after a hit or a guard, escapes throws, rolls away as it lands from a knock-down, and is played by the game, at a difficulty
of your choice, from the moment the row says so. Its Hit boxes page has the body, the attacks and what is thrown. No Counter
hits row (games/ngbc/PROGRESS.md).

The Rumble Fish (`rumblef`) has its page outside the tables too: Start (both players in, player 1 choosing both fighters, the
screen's clock held), Start over in the middle or a corner, sides swapped or not, the Stage (all eight), Health refills, Clock
runs, Gauge refills (Offense and Defense together, which is Critical, or one alone), Infinite guard gauge, an input display
(LP, SP, D, LK, SK), the combo readout, the stun and guard gauges, frame data, its log and the frame meter. Its dummy
stands, crouches, jumps, records and replays, guards (standing or crouching as the attack needs, which the game's own move
tables say, what is thrown too; a throw is not guarded), answers after a hit or a guard, escapes throws, mashes out of a
stun, and is played by the game, at a difficulty of your choice, from the moment the row says so. Its Hit boxes page has
the body (a box for each moving part that has one, turned with it), the attacks, what is thrown and the bodies that keep
the two apart; the game tests throws without a box. No Gets up row: nothing pressed while down was found to change how a
fighter gets up. No Counter hits row (games/rumblef/PROGRESS.md).

The Rumble Fish 2 (`rumblef2`) has the same Start, Start over, Stage (all nine), Health refills, Clock runs, Gauge refills,
Infinite guard gauge, input display, combo readout and stun and guard gauges. Its dummy stands, crouches, jumps, records and
replays, guards, answers after a hit or a guard, escapes throws, mashes out of a stun and is played by the game, at a
difficulty of your choice. It has frame data, the frame meter and the log, and
its Hit boxes page has the body, the attacks, what is thrown and the bodies that keep the two apart
(games/rumblef2/PROGRESS.md).

Samurai Shodown VI (`samsptk`) has a first page, outside the tables too: Start (both players in; on the character select and
the spirit select player 1 chooses for itself, then for player 2, with the screens' clocks held), Start over in the middle or a
corner, sides swapped or not, the Stage (all twelve; between two players the game draws from ten), Health refills, Clock runs, Rage
refills, Weapon gauge refills, an input display (A, B, C, D, E), the combo readout, frame data, its log and the frame meter. Its dummy stands, crouches, jumps, records and replays, guards (standing or crouching as each attack
needs: its height is read from its animation's frames ahead), answers after a hit or a guard, breaks throws (as player 1 reaches out: the
game has no way out of one once caught), recovers as it lands from a knock-down, and is played by the game, at a difficulty of your
choice, from the moment the row says so. Its Hit boxes page has the body, the attacks, what is thrown, the bodies that keep the two
apart and throws. No row for mashing out of a stun (none seen in the game) and no Counter hits row (games/samsptk/PROGRESS.md).

Senko no Ronde (`senko`), a one-on-one shooter seen from above, has a first page, outside the tables too: Start (both players in;
player 1 chooses for itself, then for player 2, with the select's clock held), Start over where the round began, sides swapped or not,
the Stage (all eight arenas), Health refills, Clock runs, Gauge refills, Boss forms stay, an input display (A, M, S), the combo
readout, and the health and gauge in figures. Its dummy keeps still, records and replays, answers with a button after a hit, and is
played by the game, at a difficulty of your choice, from the moment the row says so (or from the end of a boss form, whose
controls are its own). The held clock stays at three quarters while the computer plays: its ways of playing go by how much of the
round is gone. Its Hit boxes page has where a Rounder can be hit, close attacks, shots and the bodies that keep the two apart. It
has no jump or crouch; guarding rows and frame data are not done (games/senko/PROGRESS.md).

"Yes" is the row as cps2recomp has it. "New" came with this page.

## Training

| cps2recomp | mvsc2 | cvs2, cvs2mf | sfz3u | pjustic |
|---|---|---|---|---|
| Start, Start over, Start over at (middle, corners, sides swapped) | yes | yes | yes | yes, but no corners: the arena has no walls (middle, sides swapped) |
| Stage | yes | yes | yes | yes |
| Clock runs | new | new | new | yes |
| Combo readout: hits and damage, what came back with a refill and what is for good, the round's best | new: "for good" and "back", MvC2's own red health | yes | yes | yes |
| Stun readout | new | yes, with the guard gauge | yes, with the guard gauge | does not apply: no stun gauge seen |
| Custom combo time | does not apply: none in the game | new (A groove) | **missing**: the V-ism's timer is not found in this board's records | does not apply |
| Input display | yes | yes | yes | yes |
| Frame data: startup, active, recovery, advantage | yes, projectiles and assists too | yes, projectiles too | yes, a character's own attacks only | the same as sfz3u |
| Frame data log (frame_data.csv) | new | new | new | yes |
| Frame meter | yes; airborne and thrown frames new | the same | the same | yes |
| Timing help (no match in cps2recomp) | new: attacks on a character coming in, guard breaks, delayed hypers | new: parry, Just Defend, roll cancel | **missing** | **missing** |
| Health refills: after a moment, or at once | new: it was at once only | new | new | yes |
| Gauge refills | yes | yes | yes | yes, the teams' gauge |
| Infinite guard gauge | does not apply: no guard gauge | new | new | does not apply: no guard gauge |
| Fixed damage | does not apply: a hit's damage is not random | does not apply, the same | **missing**: whether a hit's damage is random is not read | **missing**: not read |
| Training online | new: the host turns it on for both, during the match | new | new | new |

## What the frame data counts

Startup is the frame a move first hits on (a table that counts the frames before it has one less), active the frames its
attack box is out, and recovery the frames after that until the character can attack again. The advantage is who can attack first
and by how many frames. Frames a hit's freeze holds are not counted.

In cvs2, cvs2mf and mvsc2 these are the fight's own frames, not the screen's. At their usual speed these games run the fight
twice in every fourth frame, so a move of 29 frames takes about 23 of the screen's, one more or less as the doubled ones
fall. (Until 2026-12-26 the screen's were counted.) Timing help still counts the screen's frames, which are the ones a player's
hands work in.

Compared with published figures (2026-12-26; the tables have one less startup, as above):

| Move | Published | Here |
|---|---|---|
| cvs2, Sagat crouching heavy punch | 7 / 8 / 14, +2 | 8 / 8 / 14, +2 |
| cvs2, Geese crouching heavy punch | 3 / 9 / 27 | 4 / 9 / 27 |
| mvsc2, Magneto crouching light kick | startup 1 | 2 |
| mvsc2, Mega Man standing light kick | startup 1 | 2 |
| mvsc2, Iron Man down-forward heavy kick | startup 2 | 3 |

No published active, recovery or advantage was at hand for mvsc2. Those were measured instead, by pressing an attack on each
frame in turn for both sides (PROGRESS.md).

## Hit boxes (a page of its own, as in cps2recomp)

| cps2recomp | mvsc2 | cvs2, cvs2mf | sfz3u | pjustic |
|---|---|---|---|---|
| Show hit boxes | yes | yes | yes | yes: the volumes the game tests, as the camera sees them |
| A colour for each kind, or hidden | new: hurt, attack, projectile, push, throw | new: the same five | new: hurt, attack, projectile, push | yes: hurt, attack, projectile |
| Throw range | in the throw boxes: the game has no range to show outside a throw's own frames | yes | **missing**: the throws' tests are not read | **missing**: the throws' tests and the volumes that keep the players apart are not read |

## Dummy

| cps2recomp | mvsc2 | cvs2, cvs2mf | sfz3u | pjustic |
|---|---|---|---|---|
| Dummy does: own controls, stands, crouches, jumps, record, replay, replay any slot, played by the game | new: any slot; the rest yes | the same | the same | yes |
| CPU difficulty | yes | yes | yes | yes |
| Coin records and replays | new | new | new | yes |
| Recording slot (three) | new | new | new | yes |
| Recording starts: at once, after 1 or 3 seconds | new | new | new | yes |
| Replays start: at the first press, as recorded | new | new | new | yes |
| Guards: always, after a hit, at random, first hit only, standing only, crouching only | new: at random, first hit, only one way | the same, and the game's own parry, Just Defend and never | the same as mvsc2 | the same as mvsc2 |
| While guarding | new: advancing guard, variable counter, or at random | new: guard cancel attack, guard cancel roll, or at random | new: Alpha counter, or at random | **missing**: the counters out of a guard are each character's own moves |
| Answers with the recording: after guarding, after being hit, either | new | new | new | yes |
| Answers now and then | new | new | new | yes |
| Throw techs: always, at random | new | new | new | yes |
| Gets up | yes: where it fell, rolling away, at random | yes: as it falls, safe fall, at random, delayed rise | yes: as it falls, quick rise | yes: as the game has it, at once, rolling away, towards or aside, at random |
| Air recovery | does not apply: the game recovers by itself | does not apply: no recovery in the air | new: neutral, forward, back, at random | **missing**: none found after a throw; not tried after every hit |
| Mashes out of stun | new | new | new | does not apply: no stun seen |
| Counter hits: always, at random | does not apply: no counter hits in the game | new | **missing**: where the game decides one is not found | **missing**: not read |

These rows here have no match in cps2recomp: **Answers with a button** (one press as the dummy's stun ends, with nothing to record) and
**Player 2 joins** (mvsc2 and the cvs2 games). A third is mvsc2's alone: **Calls an assist** (a partner, again a second after the last one left).

Frame advance is not a row in any menu, on purpose: with the game paused, O on the keyboard or the right trigger goes on by one frame.

## Where it is

- `runtime/dummy.h`: the dummy, its rows and the Hit boxes page's. A game says what can be done in it (`DummyOptions`: guard
  actions, a throw's tech, getting up, its own guards) and, each frame, what its dummy is going through (`DummyView`).
- `runtime/shown_boxes.h`: the hit boxes shown with the picture they belong to. The picture on the screen is two frames behind the
  game's memory (three in `sfz3u`); by which frame buffer the display reads, the boxes are those of the step drawn in it. How far
  behind a game is, is found by moving a player in its memory and looking when the picture moves (`ShownBoxes`' number: 2 in
  `sfz3u`, 1 in the others: `mvsc2`, `cvs2`, `cvs2mf`, `ggxx`, `ggxxac`, `fotns`, `mbaa`, `pjustic` and `ikaruga`; `undefeat` has its own way).
- `runtime/training.h`: the readouts. `runtime/session.h`: the session and Start over.
- The game's side: `games/mvsc2/src/game.cpp`, `games/cvs2/src/engine.h`, `games/sfz3u/src/game.cpp`, `games/pjustic/src/game.cpp`.
- All of it is off in a game of your own and online, and then the board computes the same (`--frame-hash`). A training
  session starts with Health refills at "After a moment".
