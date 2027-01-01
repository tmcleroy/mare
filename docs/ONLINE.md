# Online play

Two players, each on their own machine, play a game's two-player mode together, with **rollback** netcode. It is the online
play of the author's other ports (`frontend/netplay.*`), with an introduction service of MARE's own (`online/`). Every game
here has it but Strider 2, which is for one player (`players = 1` in its game.cfg: no Online card, no Online page in the menu),
and The Typing of the Dead, as typed keys are not sent (`maple_keyboards`).

## Starting a match

Each player needs the game and its ROM set, and the same program for it ([below](#which-copies-can-play-each-other)). The launcher's **Online** page has the open
matches, those hosted on the same home network (which need no service), a box for a code, Host a match, and the waiting room with its invitations; a game's own page has an **Online** card.
A host with a name is in the lobby under it; without one, only those given the code can join. In the game, the menu's
Online page has **Host a match**: the game goes on until someone joins.

    sfex2p --roms sfex2p.zip --host              # shows a code
    sfex2p --roms sfex2p.zip --join CODE         # or ADDRESS[:PORT]

    sfex2p --roms sfex2p.zip --watch CODE        # watch a match under way

Other options: `--net-spectators` (the host: others may watch), `--net-name NAME`, `--net-list` (in the lobby), `--net-delay N` (the host's input delay, 0 to 8), `--net-service
URL|off`, `--net-relay on|only|off`, `--net-forward on|off`, `--net-lan on|off`, `--net-port N`.

## Which copies can play each other

Both sides run the same game from the same controls, so both programs must be made of the same things. Each says a number for that, its online build, and
one with another number is turned away. The release it came from doesn't matter.

- `tools/online_build.py` makes the number: a hash of every source of this repository that goes into the game's program, its translated code, and the
  build files' compile options. It is worked out from the files alone, so macOS, Linux and Windows have the same one for the same release.
- **Why that is safe**: the same number means the same sources and the same translation, which is all that the same version used to promise. It leans to
  the safe side: another number for a change that plays the same, never the same number for one that doesn't.
- **What shows that nothing is left out**: `tools/online_build.py ID --check BUILD` compares it with ninja's own record of what the compiler read.
  `tools/make_app.sh` and `naomi/tools/build_programs.sh` stop on a file that isn't counted, and a release stops if another system has other numbers.
- **What it doesn't see**: the compiler itself, and the libraries a machine has installed. The same version never promised those either, as each system has
  its own. If a new compiler is found to play differently, raise `kProtocol` in both `netplay.h`.
- The launcher and the service compare the version too. It is now the same words for every release (`frontend/online_version.h`), so they let all of
  them meet; a game with another number is turned away when it joins. Change the words when older releases should no longer be shown together.
  0.1.0-alpha.1 says its own version and plays only with itself.
- A change to code that every game shares (the front end, online play) gives them all another number. Only a game that a release leaves alone stays together.

## How two games reach each other

1. **Straight.** Each side asks two public STUN servers how the internet sees its socket, and tells the service that and its
   addresses at home. Both send to all of the other's addresses, which opens their routers.
2. **Through a forwarded port.** The router is asked for one, by UPnP or NAT-PMP, as Fightcade does (`frontend/portmap.h`). It
   is given back when the match ends.
3. **Through a relay**, the last resort, for a network that lets neither through (`frontend/turn_client.h`): Cloudflare's
   TURN, with credentials from the service. "RELAY" shows by the ping. Such a match goes on trying the straight way every
   second, and moves to it once a packet has gone there and back.

The log says which way was used, and why the others were not. It has the addresses in it, this side's and the router's; what the launcher
makes of it to send for help (Save a problem report, Copy the log) has not, nor the match's code
(`recomp-common/launcher/src/private_words.h`). No game shows an address on the screen, as people stream it.

## In a match

- **The host's game is the match's**: it begins at the board's power-on with the host's settings. Each player puts in a coin
  and presses Start. The host is player 1, unless Preferred side says otherwise.
- **Off for both**: the training mode, the practice tools, save states, pause, rewind and speed.
- **Each player's own**: their controls (player 1's, whichever side they play), autofire, picture and sound.
- **T** opens the chat. **Esc** asks "Leave the match?"; R there starts the board again for both. On a gamepad the lines name its own
  buttons (`frontend/pad_in_use.h`).
- If the other player drops, the host's game waits for them with the same code.

## Sets

In the fighting games the host's **Set format** (the launcher's Online page, under Host) is Casual, or first to 3, 5 or 10. Both players
and the viewers see the score at the bottom of the picture (in Casual, the games each has won), and by a name how many that player
has won in a row, from two. The set won, its winner is shown; **Esc, then M** (a gamepad's Y) asks for a rematch, which starts from
0-0 once both have asked. The game itself goes on as it would.

What counts is a game one player won from the other, as the game itself keeps its rounds: a draw is nobody's, and neither is
anything against the computer. It is counted when the game puts its rounds away, a few seconds after the last one, and only from
frames both players' controls are known for, so everyone counts alike (`frontend/first_to.h`; where each game keeps its rounds:
`roundsWon` and `people` in its `src/features.cpp`).

## Watching

A match under way whose host has **Allow spectators** on (the launcher's Online page; on unless switched off) shows **Watch** in the
lobby. Up to eight can watch, and control nothing: the host sends each the game as it was at a frame both players' controls are known
for, about 0.8 MB in Street Fighter EX2 Plus, then the controls of every frame since. A viewer's game runs on those with nothing
guessed, catches up unseen when it is behind, and compares its fingerprint with the match's every second. The players see how many
are watching.

## Rollback, and what it costs

A player's own controls are held back 2 frames; the other's are guessed until they come. After a wrong guess the board is put
back and the frames since are run again, unseen and unheard, in one frame's time, 8 at most. Every second the two compare a
fingerprint of the whole board; if it differs the match stops and says so.

In a fight, on an Apple M4 with 110 ms of ping and 1 packet in 100 lost, a frame run again takes 3.0 ms in Bloody Roar 2 and 4.9 ms
in Rival Schools, the dearest, the going back included; keeping the board takes 0.5 ms. A 60 Hz frame is 16.7 ms: 39 of Rival
Schools' 3,400 frames took longer. Not measured on a Steam Deck; at about half the speed the dearest games would have room for one
or two frames run again, so a long way between two players may show there.

## Checks

- `boards/zn/checks/online.sh BUILD GAME ROMS`: two copies on this machine over a made-up bad line, both in
  the game and playing; every second's fingerprint must be the same.
- `boards/zn/checks/online_set.sh`: a first to 3 with a viewer who comes in the middle, won, and its rematch: all three must count alike.
- `make check-dummy`: its part `sets` plays each fighting game's own games between two, with a loser who goes on and one who doesn't.
- `WATCH=1 boards/zn/checks/online.sh ...`: two viewers as well, who come 15 and 30 seconds in; every second they see must be the match's.
- `boards/zn/checks/relay.sh BUILD GAME ROMS`: the same by a code, through a TURN server on this machine: one side or both only
  able to use the relay, neither needing it, and a straight way that opens late (needs coturn and Node.js).
- `node --test online/test/*.test.js`: the service.
