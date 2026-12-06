# The boot splash (Android edition)

"Slate OS" in white on black, a bar, and one line saying which step of
the start has been reached. It is there so that a start can be told from
a hang: before it, nothing was drawn between the Home press and Android's
boot animation.

It is the Linux edition's splash program, `ui/tools/slate-splash.c`, built
as its plain variant (`-DSLATE_SPLASH_PLAIN`): no artwork, no fade, no
greeting. `build.sh OUTDIR` builds it; `./cascadia k93 build` with
`CASCADIA_EDITION=android` does that and puts it in the bundle
(`SLATE_SPLASH=off` leaves it out, `SLATE_SPLASH_DIR=` takes one already
built). `make-assets.py` renders the wordmark and the step texts with the
Montserrat face that LVGL ships (SIL OFL 1.1; fetched by
`ui/scripts/fetch-lvgl.sh`).

## What is on the screen, and when

| from | what | who draws it |
|---|---|---|
| the Home press | black | the boot loader; nothing here can draw before the kernel runs |
| stage 1 | the splash: wordmark, bar, step | `slate-splash`, started by `devices/a5/initramfs/init` first thing |
| the boot animation's process exists | the splash's last picture, standing still | nobody: the splash has stopped, Android has not drawn yet |
| the animation's first picture | Android's boot animation | Android |

The measured times are in ANDROID_DEVELOPMENT.md (2026-12-04, Alpha 0.2).

## The steps

The bar is not an animation. A step is written to `/run/slate-splash` as
`PERCENT ID` by the script that has just reached it, and the bar moves
then and at no other time. The percentages are where each step fell
between the splash's first frame and the boot animation in a start from
the iPad's own flash, so a bar that stands still means a step that is
taking its time (reading the flash takes six seconds), and the line under
it says which.

| % | id | text | written by | when |
|---|---|---|---|---|
| 0 | `start` | Starting | stage 1 | the splash is started |
| 13 | `base` | Starting the base system | stage 2 | stage 2 begins (after stage 1's wait for the cable) |
| 14 | `store` | Looking for Android's files | `slate-android boot` | the launcher begins |
| 15 | `flash` | Reading the tablet's storage | `flash_mount` | the flash reader is started (no computer on the cable) |
| 50 | `cable` | Android's files are on the computer | `store_pick` | the computer's store answered |
| 53 | `memory` | Preparing memory | `start` | the store is chosen; compressed swap is set up |
| 60 | `images` | Opening Android's system | `start` | the store and the images are being mounted |
| 63 | `android` | Starting Android | `start` | Android's init is about to be started |
| 69 | `services` | Android: system services | the guard | Android's storage daemon (`vold`) exists |
| 94 | `display` | Android: the display | the guard | `surfaceflinger` exists |
| 100 | `handover` | Android is starting | the guard | `bootanimation` exists: the splash is told to stop |
| - | `failed` | Android could not be started | `die` | the launcher gave up (its reason is in the kernel log) |

With the computer's store the steps between 15 and 50 are not taken and
the bar jumps: the percentages are the flash start's.

## The hand-over to Android

The splash ends when the launcher writes `hold` to
`/run/slate-splash.done`: it stops drawing and leaves the picture where it
is, with the console still in graphics mode. Two things in Android used
to wipe the screen long before there was anything to show, and both were
changed so that the picture stays:

- the stock buffer allocator cleared the framebuffer when it first mapped
  it, which SurfaceFlinger makes it do as it starts
  (`android/patches/hardware/libhardware/0002-...`);
- the boot animation swaps one black frame as soon as it runs, seconds
  before its first picture is loaded. `hwcomposer.k93` now composes
  frames that are black all over without copying them to the panel, until
  the first frame that is not; that one is copied out whole.

Without a splash (a start over ssh, `SLATE_SPLASH=off`) the screen is
black to begin with and nothing is different.

## Turning it off for one start

Hold **Volume Up** while the kernel starts, or put `slate.diag` on the
kernel's command line: stage 1 leaves the screen to the console.

`slate-android stop` gives the console its text back
(`slate-splash --console`).

## Not done

- Nothing is drawn before the kernel runs. That part belongs to the boot
  loader, which this project does not change.
- The six seconds of reading the flash are one step. The flash reader
  does not report how far it is, and it was left alone.
- The kernel could draw a logo 1.4 s before stage 1 runs. Not done: it
  needs the quiet boot's logo suppression changed in the kernel.
