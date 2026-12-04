# Cascadia UI v0.1.0: hardware test report

**Device.** iPad 2 Wi-Fi (iPad2,1, K93AP, S5L8940X).  Linux 6.12, booted
into RAM by `./cascadia k93 flash --kdfu` from iOS 9.3.5 jailbroken with
Carbon.  Root: the Alpine 3.24.1 initramfs.  Display: simplefb 1024x768
XRGB8888, stride 4096.  Touch: "S5L8940X Capacitive TouchScreen",
`/dev/input/event0`, 0..4096 on both axes.

**Dates.** 2026-12-01, 21:51 to 22:08 AEST.

**Binary.**
- `cascadia-ui` v0.1.0, 1,219,272 bytes, SHA-256
  `57742078644ea3667038f64a95bfae223254dafbda684502f12cf6a8666eeb8e`.
- `CASCADIA_UI_VERSION=v0.1.0 ui/scripts/build.sh` after `clean` reproduced
  the same hash twice.
- LVGL v9.2.2 (`7f07a129e8d7`).

**Method.** Everything was driven from the computer over ssh:
- **Input:** SIGUSR1/SIGUSR2 and the control FIFO.  Its `tap` and `swipe`
  go through LVGL's own pointer input, but not through the kernel's touch
  driver.
- **Screen:** read back from `/dev/fb0` (`ui/scripts/fbshot.sh`).
- **Metrics:** the UI's own `metrics:` lines.

No finger was used for the results below except where said.

## Measurements

| | dev build (21:52-21:58) | v0.1.0 binary (22:07) |
|---|---|---|
| resident memory | 1.76 MB (0.64 MB anonymous) | 1.50 MB |
| peak resident (VmHWM) | 1.76 MB | 1.50 MB |
| MemAvailable, UI running vs not | no measurable change (409-411 MB either way) | 408 MB |
| CPU, idle dashboard | 0% (top and own accounting) | 0% |
| frame time, tab slide (largest redraw: 1024x520) | 7.3-7.9 ms avg, 9.9 ms max | 7.8-8.2 ms avg, 12.8 ms max |
| CPU, tab changing every 2 s | 4-7% of one core | 5-7% |
| synthetic tap -> frame on screen | 10.5-16.2 ms avg, 26 ms max | - |

The target was less than 40 MB of extra RAM.

The raw lines are in the release archive, `metrics-v0.1.0-on-ipad2.txt`.
That folder is not in git; see "Where the results are" at the end.

## Verified on the iPad

| Item | Result | How |
|---|---|---|
| framebuffer detection | XRGB8888 (R 16, G 8, B 0), 1024x768, stride 4096: correct colours | `--probe`, screenshots |
| console handoff | KD_GRAPHICS while running; KD_TEXT and fbcon redraw after | screenshot after Exit |
| fbkeyboard | stopped by the session; started again after Exit, after a crash, and after `cascadia-ui-stop` | `pidof`, screenshots |
| Applications / Media / System tabs | render with live data | screenshots 01-03 |
| tab switching | tab bar (tap), SIGUSR1, swipe (a swipe starting on a tile does not open it) | screenshots, after the fix |
| dock icons | Settings, System, Wi-Fi, Console (exit dialog), Power (dialog) | `tap` through LVGL |
| Settings | renders; brightness slider set the WLED to 1024/2047, the volume slider set Master to 26% (both read back, then restored) | sysfs, `amixer` |
| System screen | device, CPU, memory, battery, network, display, UI figures | screenshot 11 |
| Wi-Fi screen | `wifi scan` parsed, 9 named networks listed | screenshot (not in git: network names) |
| calibration, touch test screens | render; the test draws the trail with raw/screen coordinates | screenshots 21, 22 |
| chime | WAV generated, `aplay` exit status 0 | log |
| Exit to console | UI exits 0, console and fbkeyboard back | screenshot 15 |
| crash recovery | a segfault (dialog footer, fixed) left the console and fbkeyboard back by themselves | log: exit status 139 |
| boot hook | stage 2's Cascadia UI section, run on the live iPad: waits for the touchscreen, stops fbkeyboard, starts v0.1.0, logs to the kernel log | log, screenshot 30 |
| boot hook without a touchscreen | gives up after 30 s; the console stays | a stand-in binary |
| ssh | never interrupted, across every start and stop | |

## Probably verified by hand: a Wi-Fi join

Between 22:01 and 22:02 a network was joined and remembered
(`/etc/wifi/networks/`, 22:01:36).  At that time the UI held the screen,
fbkeyboard was stopped, and no ssh session was open.  That points to the
UI's Wi-Fi screen, its password keyboard and real touches through the
kernel driver.  It is not confirmed.

## Not verified

- **Touch with a finger**, everywhere else: the default mapping (device
  ranges scaled to the screen), the calibration flow, and gestures from the
  real digitizer.
- **Home pressed three times**, to exit.
- **The new boot image itself.**  Its bundle SHA-256 is
  `dfd1eb60c35ea91faee36a05759e9c8844d25b7ca91134eb38932e92df482269`; it
  has the UI, the stage 2 hook and the ssh mode fix.  What was checked:
  - offline: the archive's contents and modes;
  - on the live system: the hook itself.

  Booting it needs Carbon again and `./cascadia k93 flash --kdfu`.
- **Restart to iOS and Power off** from the Power dialog: not pressed.
  They run the system's own `reboot` and `poweroff`.
- **Headphones**, and the volume buttons changing the slider (the UI
  re-reads the mixer every 5 s).
- **Any other board.**  The iPad mini's image leaves the UI out by default.

## Bugs found on the device and fixed before the release

1. **Dialogs segfaulted.**  LVGL creates a dialog's footer only with its
   first button, and the code styled it before that.
2. **The Wi-Fi scan dropped most networks.**  The check for escaped names
   searched the rest of the output, not just the line.
3. **Swipes never changed tabs.**  The gesture bubbled past the content
   window to the screen.
4. **A swipe over a tile also opened it.**  LVGL sends CLICKED after a
   gesture.
5. **Dialogs looked wrong.**  The backdrop was light and the footer buttons
   clipped.
6. **The image had loose ssh modes.**  `/etc/dropbear` (and `/root` in the
   layer) were 0775, from the build machine's umask 002.  Now the layer is
   tightened, both builds use umask 022, and the build checks the modes
   (`tests/test-ssh-modes.py`).

## Where the results are

- In git: the screenshots without network names, `gallery/ipad2-cascadia-ui/`.
- Not in git (`/mnt/development/releases/cascadia-ui-v0.1.0/`):
  - the binary;
  - `SHA256SUMS`;
  - every screenshot;
  - the metrics;
  - the session log.

  The Wi-Fi and connected-dashboard screenshots stay there because they show
  network names.
