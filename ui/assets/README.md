# ui/assets: artwork supplied by the owner (not in git)

`scripts/make-assets.py` reads these files and writes what the iPad uses
into `ui/build/gen/`:

| File | What | If it is missing |
|---|---|---|
| `wallpaper.png` | the home screen's wallpaper (now: `Background1.png`, 739x415).  Any size: it is cropped to 4:3 around its centre and scaled to fill 1024x768, never stretched. | a dark gradient |
| `logo.png` | the Slate OS mark, on a transparent background | the mark is cut from `NewOSIpad.png`; with neither file, a plain stand-in of three bars is drawn, so that a clone builds |
| `NewOSIpad.png` | the approved design, the reference for v0.3 | (needed only while there is no `logo.png`) |

Everything here except this README stays out of git (`.gitignore`): the
artwork's licence is the owner's to settle before it is published.
