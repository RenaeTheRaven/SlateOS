# Cascadia UI v0.2: plan and status

## The direction (2026-12-01)

The home screen is for **applications**, not for watching the system.  v0.2
replaces v0.1's dashboard (three tabs of tiles, a dock, CPU and memory
figures on the home screen) with **Start**: a modern take on live tiles,
landscape 1024x768.  It aims for Windows Phone's clarity, with the polish of
iPadOS and Xbox.

- Coloured rectangular tiles, corners rounded only a little (6 px), clean
  type and one spacing throughout.
- Several tile sizes, live where there is something live to show.
- A minimal status bar (time, battery, connectivity), and the greeting with
  the date.
- Long-press to customise: move, resize, unpin.  A separate All apps
  drawer.  An AURA shortcut.
- Vertical scrolling as apps are added.
- Everything about the machine itself moves to **Settings > System
  information**: CPU graphs, memory, hardware, network, performance figures.
- **Unchanged:** native C on LVGL, drawn in software, and v0.1's
  performance targets.
- **Avoided:** blur, shadows, layer opacity, and animation that does not
  help.

Nothing of v0.1 that works is thrown away.  The framebuffer, touch, console
and keys layer, the system readers, Settings, Wi-Fi, calibration and the
touch test, the dialogs, the session scripts, the boot integration, the
control FIFO and the metrics all stay as they were.  Only `dashboard.c` is
gone; its pieces moved.

## Done in this iteration (on the iPad, 2026-12-01)

| Part | What | Checked |
|---|---|---|
| Start (`src/ui/start.c`) | 8-column grid of 104 px cells, 10 px apart.  Small 1x1, medium 2x2, wide 4x2, large 4x4.  First-fit packing in order, so small tiles fill the gaps.  Scrolls vertically. | screenshots; a 12-tile large layout scrolled |
| Live tiles | **Clock** (time, date).  **Calendar** (weekday, day, month).  **Weather** (temperature, conditions, place, high/low; its colour follows the sky; asks for a place when none is set).  **Music** (now playing, or the library count and volume).  **AURA** (gradient tile). | screenshots; Music "Now playing" with a silent test track |
| Customising | Long-press enters it.  The chosen tile gets a border, an unpin button and a resize button (through the sizes that app allows).  Drag it to where it should go.  Done, or a tap on empty grid, leaves.  Kept in `/etc/cascadia-ui/start.conf`. | resize, drag onto another tile, drag to the end, unpin; the file after each |
| All apps (`drawer.c`) | Alphabetical, under letter headings.  Tap to open; Pin to Start or On Start (which unpins). | screenshots; pin from the drawer added the tile at the end |
| AURA | A gradient button in the header and a tile.  Without AURA installed it opens a placeholder.  A manifest named `aura.app` takes it over. | screenshot |
| Apps (`apps.c`) | A registry of the built-in apps, plus manifests (`*.app`) from `/usr/share/cascadia/apps` and `/etc/cascadia-ui/apps`.  A fullscreen app gets the screen and the touchscreen: the UI stops drawing and comes back when the app exits.  Home x3 ends the app. | a test manifest that blanked the framebuffer for 5 s: screen black, then fully redrawn |
| App screens (`apps_screens.c`) | Clock; Calendar (LVGL's month view, today marked); Weather (set a place by name, refresh); Music (WAV library, stop, chime, volume); AURA placeholder | screenshots |
| Weather data (`live.c`) | Open-Meteo, no key, over busybox wget + HTTPS, every 30 min, only after a place has been set.  The name is percent-encoded. | `tests/test-weather.c` against Open-Meteo's real replies; on the iPad: the tile shows the network error |
| Settings > System information | A Performance card (CPU per core over 60 s, memory) above v0.1's device, processor, memory, battery, network, display and UI sections.  Back returns to wherever it was opened from. | screenshot |
| Settings > General | System information, Wi-Fi, Start (Customise, Reset layout) | screenshot |

**Performance**, the v0.1 targets kept:

| | v0.2 |
|---|---|
| Resident memory | 1.73 MB (default Start), 1.79 MB (12 large tiles) |
| Idle CPU | 0%, with no frames drawn at all (the clock tile changes once a minute) |
| Scrolling a full screen of tiles | 6.5-7.1 ms per frame (max 13.6 ms), 5-9% of a core while scrolling without a break |
| Binary | 1.25 MB static (v0.1: 1.22 MB) |

## Found on the device, not the UI's

- **DNS on Wi-Fi** (fixed in v0.3.0, PLAN-v0.3.md).  `/etc/resolv.conf` named the DNS server the network's DHCP
  handed out, on another subnet, which does not answer the iPad; no name resolved
  and Weather could not fetch.  The `wifi` script's DHCP (`udhcpc -S`) does
  not appear to write the network's DNS server.  This is to fix in the
  image (`devices/a5`), not in the UI.  The UI's own DNS was left as it was.

## Still to do for v0.2

1. **Weather end to end on the iPad**, once DNS works (above).
2. **Finger testing**: long-press time, drag feel, edge cases.  So far only
   synthetic input has been used.  Also: auto-scroll while dragging a tile
   to the top or bottom edge (today a tile can be dropped only where the
   grid already shows).
3. **A layout that survives a reboot.**  `start.conf` (and `weather.conf`)
   are in RAM.  Copy them to `build/k93/keep/etc/cascadia-ui/` and bake them
   in, or keep them on a writable partition once there is one.
4. **AURA** itself: its manifest, and what it needs from the UI (a voice or
   text entry point, how to hand the screen back).
5. **Music beyond WAV**: needs a decoder in the image (mpg123 or ffmpeg's
   libs, or similar), and the size it costs.
6. **Calendar events**: a source (a local ics file first) for the tile's
   "No events".
7. **Text console as an app** (a terminal), so that Console need not leave
   Cascadia.
8. **Commit the boot image with v0.2**, and tag v0.2.0 after a finger run.

Not planned: blur, translucency over large areas, wallpaper images,
animated tile flips.  Each costs a full-screen blend per frame on this CPU
and adds nothing to using an app.
