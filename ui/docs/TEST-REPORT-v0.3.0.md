# Slate OS v0.3.0: hardware test report

**Device.**  iPad 2 Wi-Fi (iPad2,1, K93AP).  Linux 6.12 in RAM, kDFU from
iOS 9.3.5 (Carbon).  1024x768 XRGB8888.

**Date.**  2026-12-01, 22:50 to 23:30 AEST.

**Binary.**  `cascadia-ui` v0.3.0, 1,533,352 bytes, SHA-256
`2eb05719bde96f43a67ef5829d44fdc2f490707222668fb982c96cf40d9e1787`.  Built
with `ui/scripts/build.sh clean && CASCADIA_UI_VERSION=v0.3.0
ui/scripts/build.sh`.  It needs the same `ui/assets/` artwork (not in git),
because the logo is compiled in.

**Method.**  As for v0.1.0: the control FIFO for input (`tap`, `swipe`,
`longpress` through LVGL's pointer, not the kernel's touch driver),
`ui/scripts/fbshot.sh` for the screen, and the UI's own metrics lines.

## Measured

Scrolling a 13-tile layout taller than the screen, up and down every 2 s
(`ui/scripts/bench.sh`):

| Variant | Frame time, avg / max | CPU while scrolling |
|---|---|---|
| v0.3 dev: translucent tiles over the wallpaper | 15.9 / 19.4 ms | 15-21% |
| draw band 1/3 or 1/12 of the screen (instead of 1/6) | 16.1-16.5 / 18.5-21.9 ms | the same |
| two LVGL draw threads (one per A9 core) | 17.7 / 22.6 ms | 20-22% |
| no wallpaper (for comparison) | 9.9 / 12.0 ms | 12% |
| **v0.3.0: tiles opaque while the grid scrolls, translucent when it stops** | **13.0-13.9 / 16.8-17.1 ms** | 15-20% |

Copying to the framebuffer is 1.9 ms of a frame.  The rest is LVGL drawing
the wallpaper (about 5 ms) and the tiles over it.

The other figures:
- **Resident memory:** 5.0 MB.  Of that, 0.6 MB is anonymous; the rest is
  file pages (the mapped wallpaper and the binary).
- **Idle:** 0% CPU.

## Verified on the iPad

- **Every screen renders:** Start, All apps, Settings (all nine sections),
  System information, Wi-Fi, Clock, Calendar, Weather, Music, AURA, Slate
  Store, Files, Photos, Notes and Calculator (screenshots in the release
  archive).
- **Wi-Fi DNS:** the network's DHCP hands out an unreachable DNS server.
  With the new udhcpc hook, `resolv.conf` lists that server, then the router
  and 1.1.1.1.  Names resolve, and Weather fetched and showed a live
  forecast (for a neutral place, then cleared).
- **Slate Store, end to end** with a test repository served from the build
  machine: fetch the index, App details, Install (download, SHA-256 checked,
  unpacked), the notification, Open (the app has the screen, then the UI
  comes back), Remove.  A package with the wrong SHA-256 is refused.
- **Start customisation** on the new grid (long-press, the chosen tile, its
  buttons), the notifications sheet, the drawer's pins.
- **Recovery:**
  - leaving the UI gives the console and fbkeyboard back;
  - a stop-and-start leaves one UI;
  - `cascadia-ui-stop` stops every instance.
- **The boot image** (`./cascadia k93 build`, bundle SHA-256
  `59cb0b58f0877664acbefa369e13b44b6fab3abe8df66c0299e07735b6470d63`,
  35.8 MB) has the v0.3.0 binary, the wallpaper, `slate-pkg`, the preview
  catalog and the DNS hook, with ssh's modes correct.

## Bugs found and fixed

1. **Two UIs at once.**  A fast stop-and-start left an instance behind,
   because `cascadia-ui-stop` and the session checked only the pidfile.  Two
   UIs drew over each other (and made the first benchmarks wrong).  Both
   scripts now account for every `cascadia-ui`.
2. **App details: Open and Remove did nothing after an install.**  The
   screen was reopened with its own id buffer, and the overlapping
   `snprintf` emptied it.
3. **No DNS on Wi-Fi** (above).

## Not verified

- **Touch with a finger, and Home x3.**
- **Booting the new image.**  It needs Carbon again and
  `./cascadia k93 flash --kdfu`.
- **The original logo file** (the mark is cut from the approved design).
