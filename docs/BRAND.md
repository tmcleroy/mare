# MARE's name, colours and logo

**For anyone, person or agent, who draws anything for MARE: these values are the maintainer's own. Use them as they are.**

| Colour | Value | Constant | Used for |
|---|---|---|---|
| Green | `#00ff00` | `mare::kAstroGreen` | MA in the logo; half of the launcher's floating buttons |
| Pink | `#ff33cc` | `mare::kAstroPink` | RE in the logo; the other half; what is new (`accent()`) |
| Ground | `#0d1016` | | the dark behind both |

They are an Astro City's push buttons (given 2026-12-27; color-hex.com's palette 81926). The green is **not** teal.

- **The values never change.** For a quieter or livelier look, change what is done with them: laid thinner over the ground
  (the floating buttons are at 34 %), outlined, with a glow, under scanlines. Don't mix a new green or pink.
- In the program: `launcher/src/front_draw.h` holds the constants; use those, not numbers. The logo's and the icon's are at the top of
  `assets/icon/icon.py`. Change one, change both and this page.
- The other colours of the launcher (each system's, the panes', the texts') are in `front_draw.cpp`.

## Name

MARE, in capitals: **M**ultiple **A**rcade **RE**comp. MAMR and mamr are its old name: only in old folders and in the first
online service.

## Logo

Two rows of heavy blocks, `MA` in green over `RE` in pink, with a side to them. The maintainer chose it on 2026-12-27 from
several sheets: "design of L with colours of D". It is for now: one drawn by hand is to come.

- `assets/icon/icon.py` makes all of it: `icon.svg` (the app's icon), `logo.svg` (no tile), `launcher/src/logo_shape.h` (what
  the launcher draws, `mare::logo`). Change it there, then run `make_icons.sh` as its top says.
- The launcher can have the logo drift behind everything in place of the buttons (Settings > Background shapes: Logos).
- The faces are the two colours with white laid over them at 40 % (`#66ff66`, `#ff85e0` come out); the sides are those at
  34 % over the ground. That is the logo's treatment only: everything else uses the two colours themselves.

## Icons

The launcher's icons are Lucide's (lucide.dev, ISC licence), the maintainer's choice of 2026-12-27. Don't draw one that Lucide has;
one it lacks goes in `assets/icons/panel/`, to its rules (a square of 24, a round line of 2). `assets/icons/icons.py` makes
`launcher/src/icon_paths.inc` from them. My Games is a Japanese panel's six buttons, MARE's own.
