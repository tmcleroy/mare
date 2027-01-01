# Emulators and the board, over the same scenes and loops as a console

Two programs for a Dreamcast, with no Sega code in them. Every result in docs/ACCURACY.md comes from these.

- **`player.c`** draws one kept scene: video memory and registers as a game had them, the polygons sent to the tile
  accelerator as a game sends them. It times the render and sends the finished frame buffer out of the serial port.
- **`loops.c`** times ten loops of loads and stores that were timed on a console.

A scene counts in the comparison only if nothing but the emulator can be to blame: nulldc3's refsw3 has every pixel of it
right from the lists in video memory, and the polygons as `make_scene.py` sends them give the console's picture when drawn by
the chip's rules. `make_scene.py` cannot send shadows (modifier volumes), several passes over a tile, or a clip around a hole.

The scenes and the consoles' pictures are skmp's [polly2-rtl-data](https://github.com/skmp/polly2-rtl-data); they are not
part of this repository. `pvrdmp.py` there unpacks them.

```sh
tests/emulators/build_player.sh OUT                      # player.bin and loops.elf (Debian's SH-4 compiler, in Docker)
tests/emulators/make_scene.py VRAM REGS OUT/player.bin scene.elf scene.ta
tests/emulators/compare.py RESULT CONSOLE.bmp REGS       # pixels the same as the console's, and the render's time
TA=scene.ta build/mvsc2/board_pixels VRAM REGS CONSOLE.bmp   # this project's renderer from the same polygons
```

- **Flycast:** `Flycast -config "config:Debug.SerialConsoleEnabled=yes,config:rend.EmulateFramebuffer=yes,config:rend.Resolution=480" scene.elf > RESULT`.
  With EmulateFramebuffer it writes its picture back to video memory, which is what is compared.
- **MAME:** `SCENE=scene.elf OUT=RESULT mame dc -bios 101d -video none -nothrottle -autoboot_script tests/emulators/mame.lua`,
  with `mame_boot.S`, filled up to 2 MB, in the BIOS's place (MAME says its checksum is wrong, and runs it).
- **naomicomp:** `naomi-headless --game CFG --roms ROMS --cpu interp --program loops.elf`.
