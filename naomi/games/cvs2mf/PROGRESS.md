# Capcom vs. SNK 2: Millionaire Fighting 2001 (NAOMI GD-ROM, Japan, set cvs2mf): progress

The Japanese disc (GDL-0007A, July 2001), the first release: the US disc (games/cvs2, GDL-0008) came a month later
with 236 routines changed, 22 new and the data of 18 of its 48 fighters different (its fixes and balance, the
decompilation's README). The set: MAME's cvs2mf (the same zip as cvs2's, with the same PIC) and
`cvs2mf/gdl-0007a.chd` (SHA-1 2c7969edc7ce9af1101d4803b47b321dc05503e8, CHD v5).

## How it was done (2026-11-26)

- No address was looked for by hand. gibletto/cvs2-naomi-dc's two symbol maps (symbols.txt, this disc; symbols_us.txt,
  the US one: `tools/symbols.sh cvs2 cvs2mf`) name the same routines and variables on both, so each US address of
  games/cvs2 was taken to this disc as the same name and offset (`tools/sym.py`), then checked in this disc's RAM.
  games/cvs2's features are one source for both discs (games/cvs2/src/engine.h); cvs2mf.h has this disc's facts.
- The board's region: a Japanese one (game.cfg's `region = japan`, new: the boot otherwise takes a US board, on which
  this disc runs as the US game, with its warning).
- The code: the US block list carried over by name (`tools/map_blocks.py cvs2 cvs2mf`: 37,951 of 39,900 blocks); the
  translator took the 29,281 whose hash this disc's code has (the rest are in the routines the US disc changed:
  pl_groove_set, hit_main, parry_ck, guard_ck...), then `tools/explore.sh` (4 seeds: training, arcade, versus, the
  attract and the test menu) recorded 9,261 more: 38,241 blocks. check.sh: 1,600 frames the same, 0 interpreted; a
  random two-player training fight (4,000 frames): 305 of 317M blocks interpreted.

## Checked (headless, Ryu C against Kyo P, a training fight on Kinderdijk)

- Boots to the Japanese warning, the attract, a training session through Groove Select (its Japanese text), the
  character select and a fight ("MILLIONAIRE FIGHTING" on the clock).
- In the fight's RAM: both sides' health 14,400 at the mapped records, their grooves (0, 2), Kyo's parry flag, the
  guard most 48 and 38, the scene byte 1, the credits, the system work and who is in (3), the stage (3, Kinderdijk) and
  the camera (0, -192, 192) 4 bytes nearer the system work than on the US disc (its work is 0x200 bytes, the US one's
  0x204), the teams, the computer's level times 8 (56: difficulty 2), player 1's opponent pointer = player 2's record.
  The computer's level table is at 0x0C19BD58 (found by its bytes: the name map put it elsewhere).
- Training: Guards off hit 39 of 40 crouching LKs; All guarded 39; Never (12 on this disc: its settings end one
  sooner) with the dummy holding down-back hit 39; Parry 20 of 20. Delayed rise: free after 76 frames instead of 64.
  Board damage Highest: 280 a crouching LK (200 as set). Stun and guard's lines as on the US disc.
- The graphics and file hooks: every library routine the US game.cfg names is the same bytes here, 0xC60 bytes
  sooner (the file reads but a literal word each).

## Model viewer (2026-12-25)

The US disc's (games/cvs2/src/model_engine.h) with this disc's facts: the same record fields and animation lists.

## Open

- Not seen in a window, played by hand, or listened to. Widescreen seen headless in a fight (Kinderdijk: the stage across,
  the HUD at the edges); other stages and screens not looked at.
- One panel of Groove Select (player 2's lower right) was drawn as noise in an interpreted run.
- No rewrites on this disc (round.cpp and guard.cpp are the US disc's routines).
- The training rows are cvs2's (engine.h). Checked here from two fights: Guards, counter hits (the hook at 0x0C0611F4: 246 becomes 295), throw
  techs, the custom combo's time (A groove: 144 counting down). With the features off, 7,000 frames of random play hash the same as before.
