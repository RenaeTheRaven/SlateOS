# Slate OS v0.3: the visual identity update, and independence

**The reference.**  The approved design is `NewOSIpad.png` (1448x1086, the
owner's Desktop; a copy is in `ui/assets/`, not in git).  It has:

- the home screen;
- the Slate Store (Discover, Categories, App details);
- Settings (Storage);
- a plan card: "UI Update (Apply Now)" and "Independence (Development
  Plan)".

The home screen's wallpaper is the supplied `Background1.png`
(`ui/assets/wallpaper.png`).

The shell is renamed Slate OS.  The repository, the binary
(`cascadia-ui`), the session scripts and the boot integration keep their
names, so v0.1's recovery paths are unchanged.

## Done (on the iPad, 2026-12-01)

### UI update, from the design's "Apply Now" list

| Item | Status | How it was checked |
|---|---|---|
| The updated home screen layout | done | screenshot `v03-01-start.png` next to the design.  Built from LVGL objects, not an image of the design. |
| Slate Store | done: Discover (featured app, trending, search), Categories (six, then a list), Installed (count badge), Updates (count badge), Settings (repository), App details (icon, name, category, version, download size, compatibility, description, Install / Open / Remove) | screenshots; and a full install, open and remove from a test repository over the network |
| Notifications (the bell) | done: a sheet listing Wi-Fi, charger, low battery, Store and screenshot events; a dot while unread | screenshot; Store installs and removals posted to it |
| Version indicator (v0.3) | done, next to the wordmark | screenshot |
| Tile spacing, icons and focus states | done: a 24-column grid (27.8 px columns, 12 px gaps), one outline icon set (Lucide, 72 icons, 3 sizes), a lit outline as the pressed and chosen state | screenshots |
| The purple galaxy theme and the branding | done: the supplied wallpaper; the Slate OS mark (for now cut from the design, see below); pure black app backgrounds; violet accents; dark only | screenshots |

### And from the brief

- **Live tiles** for clock (with an analog face), weather, calendar and
  music.  AURA and Slate Store tiles.  An All apps tile and an All apps
  button.  Rearrange, resize and unpin (long-press), as in v0.2.
- **Diagnostics only in Settings.**  Settings is now the design's two panes:
  System, Display, Personalisation, Sound, Touch, Storage, Network, AURA,
  About.  The full System information screen opens from System.
- **New built-in apps behind the design's tiles:**
  - Files: browses, read only.
  - Photos: shows screenshots and `/root/Pictures`, PPM only.
  - Notes: one note, saved in RAM.
  - Calculator.
  - Terminal: opens the console, for now.
- **Wallpaper cached.**  `scripts/make-assets.py` crops it to 4:3 (never
  stretched), scales it to 1024x768 and writes it in the screen's own format
  (`wallpaper.bin`, 3 MB).  The iPad maps it once at start and decodes
  nothing.
- **No blur, and no new animation.**  The tiles' "subtle transparency" is
  one alpha blend (87%) over the wallpaper.

### Measured on the iPad

| | v0.3 | v0.2 |
|---|---|---|
| Resident memory | 5.0 MB.  0.6 MB anonymous; the rest is file pages (the mapped wallpaper and the binary), so it costs no more RAM than the image already uses. | 1.7 MB |
| Idle | 0% CPU | 0% |
| Scrolling a full screen of tiles | 15.0-15.4 ms per frame (max 18.7 ms); 14-22% of a core while scrolling | 6.5-7.1 ms |
| Binary | 1.53 MB (icons and the logo included) | 1.25 MB |

Scrolling now draws the wallpaper and blends every tile in each frame.  It
holds 60 fps on average, but some frames run past 16.7 ms.  See the first
next step below.

## Not done, and why

- **The logo** is cut from the design at about 45 px and given an alpha from
  its brightness.  The original file (`ui/assets/logo.png`, transparent
  background) is still to come from the owner.  It drops in with one
  rebuild.
- **The wallpaper** is 739x415, so it is scaled up about 1.85x and is a
  little soft.  A larger original would be sharper.  It carries a
  "UHDPAPER.COM" mark, which the crop happens to cut; its licence is for the
  owner to confirm before it ships.  That is why `ui/assets/` is not in git.
- **Weather** cannot fetch on the iPad: Wi-Fi's DNS is broken in the image
  (see PLAN-v0.2.md).  The tile says so.
- **The Store's catalog** is the design's own apps (Nexora, GameHub,
  DrawSlate, FileSync, AURA Tools), marked Preview: shown, not installable,
  until a repository exists.  The install path itself works: it was checked
  with a test repository served from the build machine.
- **Screenshots in the Store's App details**: the index has no field for
  them yet.
- **Finger testing**: still synthetic input only (the control FIFO), and no
  boot of the new image yet.

## Released: v0.3.0 (2026-12-01)

See [TEST-REPORT-v0.3.0.md](TEST-REPORT-v0.3.0.md).

- **Wi-Fi DNS: fixed.**  A udhcpc hook
  (`devices/a5/initramfs/usr/share/udhcpc/cascadia.script`) keeps the
  network's DNS server and adds the router and 1.1.1.1.  musl asks all of
  them at once.  Weather now works on the iPad.
- **Scrolling: 13-14 ms a frame on average** (was 15.9 ms), with the odd
  frame at 17 ms.  Tiles are drawn opaque while the grid moves and
  translucent again when it stops.  Bigger and smaller draw bands, and two
  draw threads, measured no better (in the report).
- **Branding: final for v0.3.0.**  Every user-visible string says Slate OS.
  The mark is the approved design's own, cut from `NewOSIpad.png` at its
  full size there.  If the original file arrives (`ui/assets/logo.png`),
  one rebuild uses it.
- **Fixed:** two UIs at once after a fast stop-and-start; Store Open and
  Remove after an install.
- **Not verified:** a finger run and a boot of the new image.  Both need the
  owner.

## Independence (the design's development plan)

| Item | Where it stands | First step |
|---|---|---|
| Persistent storage (safe, non-destructive) | Everything is in RAM today, by design: nothing writes the NAND.  The mini's tree has PPN NAND tools; this iPad 2's flash kind (raw or PPN) is not known yet. | Read-only: find out this iPad's flash kind (`tools/nand/ppn.c` reads the ID only).  Then a plan for a Linux volume that iOS's partitions never see, reviewed before anything is written. |
| Slate Store: download, install, update, uninstall | install, open and uninstall work, with the SHA-256 checked, into RAM; update = install again when the index has a newer version (the Updates pane finds them) | signed indexes (the SHA-256 only protects a package against its index; the index itself is unauthenticated over plain HTTP); updates in one tap |
| An online app repository (GitHub or cloud) | the format exists: `target/store-preview.index`, with `url=` and `sha256=` per package | a static repository (GitHub Pages or Releases): `index.txt` plus `packages/*.tar.gz`, built by a script from app sources |
| Native ARMv7 apps (Alpine) | the package format is a `.tar.gz` with `app.manifest`; Hello Slate is the first one | a build script for packages; then a first real app, for example a terminal |
| Lightweight X11 compatibility | the iPad 2 already runs Xorg and XFCE over NFS (devices/a5); not inside Slate OS | an "X11 app" mode: start Xorg on the framebuffer with one client, the UI stepped aside as for fullscreen apps |
| AURA: voice recognition and speech | the shortcut, tile and placeholder exist; the microphone and speaker work in Linux | pick on-device engines that fit 512 MB (a small Whisper or Vosk model; eSpeak NG or Piper for speech) and measure them on the A5 |
