# The Typing of the Dead: English words and your own words

The arcade set (MAME's `totd`) is the Japanese release, so its words are Japanese: you type each one in romaji (the
letters under it). The English words were only ever on the Dreamcast and PC versions. If you own one of those, the
game can take its words from your copy as it loads. Your own word list works too.

None of these files are in this repository or in a release. Bring your own.

## English from the US Dreamcast disc (best)

1. Get your disc's image as a `.chd` or as a `.gdi` with its track files. Redump's name for it is
   *Typing of the Dead, The (USA)*. Any CHD that MAME's `chdman` writes will work: LZMA, deflate, FLAC or Zstandard.
2. Make a folder called `totd-dc` in your ROM folder, next to `totd.zip`, and put the image in it:

   ```
   roms/
     totd.zip
     totd-dc/
       Typing of the Dead, The (USA).chd
   ```

   For a `.gdi`, put the `.gdi` file and all its `.bin` and `.raw` tracks in `totd-dc` together.
3. Start The Typing of the Dead. The words are in English: the American release's.

## English from the PC release

The English PC release (Sega/Empire, 2000) has the same words as the UK release, with British spellings ("odours",
"Surbiton").

1. Find the `word` folder in your PC install. It holds `Z000L010.bin` and the rest.
2. Make a folder called `totd-english` next to `totd.zip` and copy the `word` folder into it
   (`totd-english/word/Z000L010.bin`, ...). Copying just the files in it also works.

If both the Dreamcast disc and the PC files are there, the game uses the disc.

## Your own words

Make a text file called `totd-words.txt` next to `totd.zip`. Put one word or phrase on each line:

```
# lines starting with # are skipped
shotgun
zombie apocalypse
where's my keyboard?
```

- Each line can be up to 40 characters: letters, digits, spaces and `! " # $ % & ' ( ) * , - . / : ? @`. Any other
  line is left out, and the game says how many it skipped when it starts.
- Your words go into every word list except the quizzes. Each slot gets the word of yours closest to it in how long it
  takes to type, so short words still come early in a stage and long ones late. A long list works best: words repeat
  when there are few.
- They take the place of the English words if those are there, and of the Japanese ones if not.
- To go back to the normal words, rename or delete the file.

## What stays Japanese

- The bosses' words. Both the Dreamcast disc and the PC release keep only placeholder lists for them.
- The kana words at the very start of the first stage. They are built into the game's program, not stored as lists.
- The menus, the instructions and the story's captions. The romaji under each word still shows what to type.

## Typing

Your keyboard works as a US keyboard. The game expects a Japanese Dreamcast keyboard, which has some punctuation on
other keys, so each character is sent as the key that types it on that keyboard: `'`, `"`, `:`, `!` and `?` type as
they show.
