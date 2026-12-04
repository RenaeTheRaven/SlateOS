# Cascadia UI, shown as Slate OS

A touch-first graphical shell for the Linux framebuffer.

- **Slate OS v0.3 (in development):** the approved design (`NewOSIpad.png`)
  built in LVGL.  It has:
  - the supplied night-sky wallpaper, cached at 1024x768, and the Slate OS
    mark;
  - live tiles over the wallpaper, and the AURA, notifications and All apps
    buttons;
  - Slate Store (Discover, Categories, Installed, Updates, installs over the
    network);
  - two-pane Settings holding every diagnostic;
  - Files, Photos, Notes and Calculator;
  - one outline icon set (Lucide).

  Plan and status: [docs/PLAN-v0.3.md](docs/PLAN-v0.3.md).  Artwork:
  [assets/README.md](assets/README.md).

- **Start (v0.2, in development):** application tiles in several sizes, live
  where there is something live (clock, calendar, weather, music, AURA), on a
  grid that scrolls.  Long-press to move, resize or unpin a tile, and an All
  apps drawer.  Above them: a minimal status bar (time, battery,
  connectivity) and the greeting.  The system's own figures are in Settings,
  System information.  The direction and its status:
  [docs/PLAN-v0.2.md](docs/PLAN-v0.2.md).
- **v0.1.0 (released)** had a dashboard of tiles in three tabs, with a dock.

Both have working Settings, System information, Wi-Fi and
touch-calibration screens.  It is native C on
[LVGL](https://lvgl.io) 9.2.2, drawn in software.  It needs no GPU, X11,
Wayland, browser or desktop environment: a framebuffer and an evdev
touchscreen are all it uses.

Written for the iPad 2 (K93AP, `./cascadia k93`) and running on it, from
RAM.  Nothing in the UI is specific to the iPad: the framebuffer's format,
the touchscreen, the backlight, the battery and the buttons are all found at
run time.

## v0.1.0 (2026-12-01): the first release

- `cascadia-ui` v0.1.0: ARMv7 hard-float, static, 1,219,272 bytes, SHA-256
  `57742078644ea3667038f64a95bfae223254dafbda684502f12cf6a8666eeb8e`.
- Reproducible: `ui/scripts/build.sh clean && CASCADIA_UI_VERSION=v0.1.0
  ui/scripts/build.sh` at the `v0.1.0` tag gives the same file (two clean
  builds, the same hash).
- The full test report: [docs/TEST-REPORT-v0.1.0.md](docs/TEST-REPORT-v0.1.0.md).
- Screenshots from the iPad:
  [gallery/ipad2-cascadia-ui/](../gallery/ipad2-cascadia-ui/).

## On the iPad, measured (2026-12-01, Linux 6.12, 1024x768 XRGB8888)

| | |
|---|---|
| memory | **1.5 MB resident** (v0.1.0; 1.7 MB in development: 0.6 MB anonymous, the rest the static binary); MemAvailable did not measurably change with the UI running |
| idle | 0% CPU: with nothing moving it sleeps in `poll()`, and wakes once a second for the clock |
| a tab sliding (240 ms, the largest redraw) | 7.3 to 7.9 ms per frame (max 9.9 ms): 60 fps |
| tap to pixels | 10 to 16 ms on average (synthetic taps through LVGL's input path; a real finger adds the digitizer's own delay) |

The figures come from the UI itself: a `metrics:` line every 5 s in
`/tmp/cascadia-ui.log`, the System tab, or Settings, Performance overlay.

## Layout

```
ui/
  Makefile, lv_conf.h       the build (ARMv7, static), LVGL's configuration
  src/main.c                arguments, signals, the display and input drivers, the loop
  src/hal/                  fb (framebuffer), touch (evdev + calibration),
                            keys (Home x3), vt (the text console)
  src/sys/                  sysinfo (/proc, /sys), proc (commands in the background)
  src/metrics.c, ctl.c      measurements; the control FIFO
  src/ui/                   start (the home screen), apps (the registry and
                            manifests), drawer (All apps), live (weather,
                            music), apps_screens (Clock, Calendar, Weather,
                            Music, AURA), misc (toast, screenshot);
                            theme, settings, sysinfo_screen, wifi,
                            calibrate (+ touch test), dialogs, sound, overlay, stats
  target/                   cascadia-ui-session, cascadia-ui-stop (on the iPad)
  scripts/                  fetch-lvgl, build, deploy, fbshot (+ fb2png)
```

LVGL is fetched rather than vendored: `scripts/fetch-lvgl.sh` clones the
v9.2.2 tag and checks that its commit is `7f07a129e8d7`.

## Build

```bash
ui/scripts/build.sh        # -> ui/build/cascadia-ui (ARMv7 hard-float, static, ~1.2 MB)
```

The build runs in the project's build image (`cascadia-build`, which
`./cascadia k93 image` makes), with Ubuntu's `arm-linux-gnueabihf-gcc`.  It
is static, so it runs on the iPad's Alpine (musl) root as it is.  It has
NEON blending; `make NEON=0` builds without it.

## In the boot image

`./cascadia k93 build` puts the UI into the iPad 2's RAM image, in the
local layer, `/usr/local/bin`.  Stage 2 (`initramfs/sbin/p105-stage2`) then
starts it at the end of the boot.  Build `ui/build/cascadia-ui` first; if it
is missing, the image boots to the console as before.  The console is never
replaced:

- **The console stays under it.**  The glass shell and the ACM console start
  as before.  The UI only switches the screen to graphics mode.
- **No touchscreen, no UI.**  `cascadia-ui-session --boot` waits up to 30 s
  for the touchscreen.  If none appears, it does not start, and the console
  and fbkeyboard stay.
- **Started once.**  When the UI ends, by Exit, Home x3, `cascadia-ui-stop`
  or a crash, the console and fbkeyboard come back.  Nothing restarts it.
  Run `cascadia-ui-session` from the console to bring it back.
- **Off at build time.**  `CASCADIA_UI=off ./cascadia k93 build` boots to
  the console only.  So does an image with `/etc/cascadia/ui-boot-off`: a
  file at `devices/a5/build/k93/keep/etc/cascadia/ui-boot-off` goes into the
  image with the rest of `keep`.
  `CASCADIA_UI=on` adds the UI to the iPad mini's image, where it is
  untested (portrait 768x1024).  A root with the labwc desktop keeps that
  instead.

## Deploy and launch (Linux running on the iPad, on the cable)

```bash
ui/scripts/deploy.sh --run   # copy to /usr/local/bin (RAM), set the clock, probe, start
ui/scripts/deploy.sh         # copy and probe only
ui/scripts/deploy.sh --stop  # stop it: console and keyboard back
ui/scripts/fbshot.sh         # the iPad's screen as a PNG, read over ssh
```

The scripts use `root@10.55.0.2` and `~/.ssh/cascadia`.  `IPAD=` and `KEY=`
change them.

On the iPad itself:

```sh
cascadia-ui-session                # from the glass console (fbkeyboard)
cascadia-ui-session --background   # from ssh; survives the logout
cascadia-ui --probe                # what it would use; draws nothing
cascadia-ui-stop                   # end it, from ssh
```

`cascadia-ui-session` stops fbkeyboard, runs the UI and logs to
`/tmp/cascadia-ui.log`.  Whenever the UI ends it gives the text console back
and starts fbkeyboard again with stage 2's arguments
(`/run/fbkeyboard.args`).

## Leaving it, and recovery

From gentlest to strongest:

1. **Exit**: the keyboard icon in the dock, Console on the Workspace tile,
   or Settings, Session.  Each asks first.
2. **Home pressed three times** within 1.5 s leaves at once, whatever is on
   the screen.
3. **Over ssh**: `cascadia-ui-stop` (SIGTERM, then SIGKILL after 3 s).  ssh
   is untouched by the UI throughout: it does not touch the network, and
   dropbear keeps running.
4. **A crash** gives the console back from its signal handler.  The session
   script does it again and restarts fbkeyboard: this has happened once (a
   segfault in development) and the console came back by itself.
5. **The console is still dark** (for example, the session script was killed
   too): `cascadia-ui --restore-console` and `setsid fbkeyboard $(cat
   /run/fbkeyboard.args) &`.
6. **Everything**: Linux's `reboot` (or Power in the dock) goes back to iOS.
   Holding Power + Home does the same from anywhere.

What it touches is in RAM:
- the binary, in `/usr/local/bin` of the initramfs root;
- the log;
- a touch calibration, in `/etc/cascadia-ui/touch.conf`;
- screenshots, in `/root`.

It does not touch the NAND, iOS, the boot chain or the boot process.  A
reboot leaves no trace of it.

## How it treats the hardware

- **Framebuffer**: the driver's own numbers (FBIOGET_VSCREENINFO and
  FBIOGET_FSCREENINFO) are checked before anything is mapped.  Those are:
  packed true-colour, a plausible size, a stride at least a line long, the
  mapping within `smem_len`, and the pixel format from its bitfields.
  XRGB8888 is copied as it is, XBGR8888 is swapped, and RGB565 is rendered
  as 565; anything else is refused.  LVGL renders a sixth of the screen at a
  time into ordinary memory, which is then copied to the framebuffer, so
  nothing reads back from the uncached framebuffer.
- **The console**: `KDSETMODE KD_GRAPHICS` while it runs, so fbcon (kernel
  messages, the cursor) does not draw over the UI, and `KD_TEXT` after.
- **Touch**: the first evdev device with absolute X and Y and BTN_TOUCH.
  The single-touch axes are used, or slot 0 of multi-touch.  It is grabbed
  (EVIOCGRAB) for the UI's lifetime, and the grab ends with the process.
  Coordinates are scaled from the device's ranges (0..4096 here, already in
  the landscape screen's axes: the kernel driver does the
  swap) unless Settings, Touchscreen, Calibrate has written a calibration.
  That is four targets, giving swap and scale and offset per axis; it is
  kept only if its Keep button is hit with it within 10 s, else the old one
  comes back.  Test touch draws a trail with the raw and the mapped
  coordinates.
- **fbkeyboard** draws on the same framebuffer and reads the same
  touchscreen, so the session script stops it, and starts it again after.
- **Brightness**: the first `/sys/class/backlight` device (the PMU's WLED
  here, 0..2047), never set below 5% from the slider.
- **Sound**: `amixer` (Master, as a percentage) and `aplay`, in the
  background.
- **Wi-Fi**: the image's own `wifi scan` and `wifi connect`, so the console
  and the UI agree on the remembered networks.
- **GPU**: not used.  `/dev/dri/card0` exists (apple_sgx), and the UI says
  so, but nothing here depends on it.

## Control FIFO (tests, remote use)

`/run/cascadia-ui.ctl`, root only, takes one command per line:

```sh
echo 'open apps'              > /run/cascadia-ui.ctl   # start|apps|settings|system|wifi|clock|calendar|
                                                       # weather|music|aura|calibrate|touchtest
echo 'launch music'           > /run/cascadia-ui.ctl   # an app by id (built-in, or a manifest's name)
echo 'longpress 620 250'      > /run/cascadia-ui.ctl   # held 700 ms: customising Start
echo 'edit off'               > /run/cascadia-ui.ctl   # or on; reset-start for the default tiles
echo 'weather-place Oslo'     > /run/cascadia-ui.ctl   # as if typed in Weather (then fetched)
echo 'tap 700 240'            > /run/cascadia-ui.ctl   # press and release, through LVGL's input
echo 'swipe 900 300 300 310'  > /run/cascadia-ui.ctl
echo 'overlay on'             > /run/cascadia-ui.ctl
echo quit                     > /run/cascadia-ui.ctl
```

`kill -USR1` scrolls Start (v0.1: the next tab), and `kill -USR2` toggles a demo mode that
scrolls Start every 2 s (for measurements).

## Checked on the device, and the limitations

The details are in [docs/TEST-REPORT-v0.1.0.md](docs/TEST-REPORT-v0.1.0.md).

Checked on the iPad, through the control FIFO, screenshots and read-backs
of the hardware:

- the three tabs, the tab bar and swiping between them;
- the dock, and the Settings, System and Wi-Fi screens (scan included);
- the calibration and touch-test screens, and both dialogs;
- brightness and volume, read back after a slider tap;
- the chime;
- Exit back to the console with fbkeyboard;
- recovery after a crash;
- stage 2's boot hook (on the live system), and its no-touchscreen
  fallback.

Not verified yet:

- **A finger on the glass.**  All the taps and swipes above went through
  LVGL's input, not the kernel's touch driver.  A Wi-Fi network was joined
  from the glass while the UI held the screen (22:01, no ssh session open).
  That is probably the first real-finger use, but it is not confirmed.  The
  calibration flow and the default mapping need a person.
- **Home pressed three times.**
- **The boot image itself.**  It was built and checked offline, and its
  hook was run on the live system, but it has not been booted: that needs
  Carbon and a kDFU flash.
- **Restart to iOS and Power off** from the dialog (not pressed).
- **Headphones**, and the hardware volume buttons moving the slider.

Limitations of v0.1:

- **Landscape only**: Home on the left, as the framebuffer scans out.  No
  rotation.
- **Layout for 1024x768.**  Other sizes run, but the tiles are placed for
  this screen.
- **No apps to start**, and no camera viewer (the tile only reports the
  V4L2 devices).
- **No text input** outside the Wi-Fi password.  The console's fbkeyboard
  is stopped while the UI runs.
- **Calibration and settings last only until the next boot** (the root is
  in RAM).  Brightness and volume are the hardware's own state, which
  survives only as long as Linux runs.
- **Wi-Fi:** WPA/WPA2-PSK and open networks through `wifi connect`.  No
  hidden networks, and no forgetting a network from the UI.
- **Single touch**: no pinch or multi-finger gestures.
- **Software rendering only.**  The SGX GPU is detected and not used.
- **The control FIFO** (`/run/cascadia-ui.ctl`) lets root drive the UI.
  It is meant for tests and is root-only.
