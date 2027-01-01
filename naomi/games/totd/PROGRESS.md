# The Typing of the Dead (NAOMI, set totd): progress

Sega's 2000 typing game: The House of the Dead 2 with keyboards for guns. MAME's `totd` is Rev A of the Japanese
release: each word is typed in romaji (or kana). The English-language versions were on the Dreamcast and PC only.

## State (2026-11-23)

- The set: MAME's `totd` (non-merged); every cart file's SHA-1 as MAME
  0.264's naomi.cpp lists it (19 of 19). An M2 cart with no 315-5881 chip: nothing to decrypt.
- Boots in C++ (no BIOS code runs): "SYSTEM STARTING UP", the Japan-only warning, the opening ("2000.2.26"), the
  attract loop, the title.
- The keyboards (new in the toolkit: machine/maple_keyboard.h): a Dreamcast keyboard a player on the maple bus, ports B
  and C (game.cfg's maple_keyboards), answering device info, status, reset and get condition (the modifiers and up to
  six keys as USB HID usage codes, as MAME's dc-ctrl.cpp has them). The game asks ports B and C each frame. In the
  window this computer's keyboard is player 1's (SDL's scancodes are the same codes); P, O, Tab and Backspace are no
  hotkeys then. Headless: `--type FRAME:PLAYER:TEXT` ('_' a space, '/' Enter).
- Plays, seen headless: a coin and Start, the input choice (romaji or kana), the mode choice (training, story), the
  instructions, the first zombies; typing "kewo" killed both of the first two ("KE", "WO"; rank A each, the PERFECT
  count up).
- Free play: a coin through the JVS coin counter every half second while the credits (0x8C40DB80) are under three;
  the title then shows CREDIT(S) 3 and Start goes on.
- CPU: translated (22,438 blocks: the attract loop, typed stages, the chapters; tools/explore.sh has its
  recipe). Of the SH-4's instructions, 100 % translated in 6,000 frames of attract mode and 99.990 % or more in six plays
  on presses not explored (2026-12-29).
- Picture: as the other NAOMI games with no library hooks (the board's renderer). Grey and brown polygons show over
  the corridor in play (in the shots from frame 4,300 on); the PowerVR model (NAOMICOMP_VIDEO_MODEL=1) draws the same,
  so the cause is in what both share or in the scene: not looked into yet.
- Not seen: a window, sound (not listened to), player 2's keyboard in a window (one keyboard: SDL can tell two
  keyboards apart, not done), the story mode past the first zombies, widescreen.

## English (2026-12-05)

- Its words in English from the player's own copy of the English PC release (Sega/Empire, 2000): its `word` folder (or
  the files in it, Z000L010.bin and the rest) in a folder `totd-english` beside the set. games/totd/src/english.cpp puts
  them in as the cartridge loads; nothing of them is in the repository, and with no such folder the game is as the set has it.
- How: the arcade keeps its word lists in an ISO 9660 file system in the cartridge (0x0A400000, 2 KB sectors, 0x46F
  sectors; blank to 0x0A800000 after it): S000L010.BIN .. S000L200.BIN, SB01L101/201/202/301.BIN (the bosses),
  SE##L###.BIN (each group of enemies), and a small set of Z-named lists of letters (a test set; the program names both).
  A list: (a number, the offset of the text shown, the offset of the keys) to 0xFFFFFFFF, then the strings. The keys are
  the game's own codes: kana from 0x51 (あ), then ０-９, Ａ-Ｚ from 0xAC, ａ-ｚ from 0xC6, punctuation (0xE3 ？, 0xE4 ！,
  0xEA space). The PC's lists, Z000L010.bin and the rest, are the same lists from the same tools, each byte XORed with
  0x41, in the same codes: undone, a PC list is an arcade list. 249 of the 275 arcade lists have the same number of
  entries as the PC's of the same name (S for Z); each one with a PC list is put after the file system and its
  directory record pointed there (271 lists).
- The number in each entry differs between the two (it goes with the text typed: the PC's goes with the English).
- Not English: the bosses' lists (SB01: the PC's are its developers' stand-ins, ZEAL, QUAR, 1st BOSS; its bosses'
  words not found in its executable or data), and every other text and picture (menus, instructions, the story's
  captions). The romaji under each Japanese word still says what to type.
- Seen headless (`--auto-type`, the program typing each word the game waits for): stage 1 to MISSION COMPLETED and
  into stage 2 in English (TEAR, SWEATER, MANIAC, RAW MEAT, OYSTER EXTRACT, E-MAIL, T-BONE STEAK); a word's box shows
  the English (U-TURN over what is left to type).
- The keyboard: the game reads the Dreamcast's Japanese keyboard, whose punctuation is on other keys (' is Shift+7,
  " Shift+2, : is the US ' key). port/jp_keys.h reads this computer's keyboard as a US one and gives the game the key
  and Shift its Japanese keyboard would have for that character (the window and `--type` both): "!?" types.

## English from the Dreamcast disc (2026-12-07)

- The US Dreamcast disc (Sega, 2001; Redump's "Typing of the Dead, The (USA)"): its image, a .chd (any of MAME's CD
  codecs, Zstandard's too: the toolkit's CHD reader now has "cdzs") or a .gdi with its track files, in a folder
  `totd-dc` (or `totd-english`) beside the set. Used before the PC's when both are there.
- Its words: WORD.AFS in the root of the disc's file system (the root directory more than a sector: GdRom::FindRootFile
  reads it all). An AFS archive ("AFS\0", 434 files, each one's offset and size; no names), each file a list as the
  arcade's, not XORed.
- Where each arcade list is: 164 are the PC's of the same name byte for byte; most of the rest the PC's words but a
  few, the PC's being the British release's (Empire): Foul odours / odors, Lives in Surbiton / Miami, Shropshire,
  Cornwall / Hansel and Gretel. The files are in the order of their names, with three of the Dreamcast's own between
  (after SE01L129, SE04L110, SE06L107), so the place is a few runs (english.cpp DcIndex). Checked: every SE list's
  entry count the arcade's; the quizzes' flags the same but for which answer is right.
- The same as the PC's: the bosses' lists are stand-ins (ZEAL, QUAR, 1st BOSS; the four at 20-23), so they stay the
  arcade's. Files 430-433 are lists of symbols (%@%, !!!), the Dreamcast's own drills.
- Seen headless: "totd: 271 word lists in English from ... (USA).chd"; the attract mode's play typed its words.

## Your own words (2026-12-05)

- totd-words.txt beside the set: a word or phrase a line ('#' a comment; up to 40 characters of letters, digits, space
  and ! " # $ % & ' ( ) * , - . / : ? @; other lines are left out and counted on stderr). Every list but the quizzes
  (31: an answer flagged 0x10000 or 0x20000 above its number) is filled from it as the cartridge loads, over the English
  lists if they are there, else over the Japanese (244 lists).
- The number each entry carries is what it takes to type: the sum of a cost for each key (worked out from the PC's
  14,061 English entries: 96% exactly that, the rest 5 or 10 more, hand-tuned; capitals as small letters; A 3, P 6,
  digits 9-12, space 2, punctuation 8-14). Each entry gets the player's word nearest its number (within a quarter of
  it, the least used of those; none so near, the nearest), so short words stay early and long ones late.
- Seen headless: a 206-word test file, stage 1 played on `--auto-type` with its words (UNHOLLOW, WHERRYMAN, INTACTLY).

## The opening words, and the choice in the launcher (2027-01-01)

- The first stage's opening words are two tables in the program (0x0C142630, its 27th to 66th entries one kana each, and
  0x0C142BC4, 60 of two to four), in the cart as they are in RAM from 0x0C020000. They are changed where they are, so a word must fit
  its string's room: three letters mostly. In English they are the shortest list's (S000L010's) that fit; with the player's own list, theirs.
- The launcher's Words card (launcher/src/words_card.inc) keeps the choice in words.ini in the game's folder, which the game is
  given with --player-files (game.cfg's word_lists). With no words.ini: totd-words.txt beside the set, else English if found, else Japanese.
- Seen headless, `--auto-type`: RAT, OK, ANT, SLUG in English; TI, SA, MA, HETA with Japanese chosen, as before.

## Facts found

- The credits: 0x8C40DB80 (a byte; 0x8C439C32 the same), 0 to 3 with each coin. Held at 3, the count shown stays 0:
  the game works it out from the coins it counted. The NAOMI BIOS library's free-play setting does not reach it.
- The maple traffic: the MIE on port A as the other games; get condition to ports B (01406009) and C (0180A009)
  each frame.

## Not there yet

- The stray polygons in play; an explore recipe; widescreen; player 2's keyboard (a second keyboard told apart);
  skipping the opening; the remaining interpreted blocks.
