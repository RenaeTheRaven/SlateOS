# Slate OS v0.4: storage, a signed Store, games

The direction: safe persistent storage for apps and the user, an
independently hosted Slate Store with signed packages, native ARMv7 SDL2
apps, and games with framebuffer graphics, touch controls and sound.  Doom,
on an open-source engine with free data, is the first downloadable game.

**Ground rules.**  No writes to iOS's partitions or the boot chain without
explicit approval.  v0.1.0 and v0.3.0 and every recovery path stay as they
are.

## Done (on the iPad, 2026-12-01)

### Signed packages: an independently hosted repository

- **The chain of trust.**  `index.txt.sig` is an Ed25519 signature of
  `index.txt`.  The index gives each package's SHA-256, and a package that
  does not match is not unpacked.
- **`slate-verify`** (`ui/tools/slate-verify.c`, Monocypher's Ed25519,
  pinned by SHA-512) checks the index against the keys in
  `/usr/share/slate/store/keys` (from `ui/target/store-keys/`).
  `slate-pkg fetch-index` keeps an index only if it verifies.
- **Unsigned repositories are refused**, unless `/etc/slate/store.conf` says
  `allow_unsigned=yes` (development only).  The Store shows who signed the
  index.
- **Checked on the iPad:**
  - the signed index is accepted ("signed by slate-store-2026");
  - a one-byte change to it is refused;
  - an index with no signature is refused, and accepted only with the
    override;
  - signatures from OpenSSL on the build machine verify with Monocypher on
    the iPad.
- **The repository is a static directory**, so any web host serves it
  (GitHub Pages or Releases, any HTTPS server, or the build machine).
  `ui/scripts/repo-build.sh SRC OUT KEY.pem` makes it: reproducible
  packages, the index with sizes and hashes, and the signature.
- **The signing key** was made on the build machine and is kept there
  (`/mnt/development/releases/keys/slate-store.pem`, mode 0600, not in git).
  Its public half is `ui/target/store-keys/slate-store-2026.pub`.
- **Not done: hosting it on the internet.**  That is an account and a
  publication, so it is the owner's step (below).
- **Updates:** the Updates pane lists apps whose repository version differs
  from the installed one.  App details offers Update, which installs the new
  version over the old.  Checked: Doom 0.4.0 to 0.4.1 over the network.

### Doom: the first downloadable game

- **The engine:** doomgeneric (GPL-2.0, at a pinned commit), with Slate OS's
  backend (`ui/apps/doom/`):
  - **video:** 640x400 scaled 1.6x to 1024x640 into a cached frame, the
    controls composed over it, then copied out, so nothing flickers;
  - **touch:** multi-touch, so you can move and fire at once.  A D-pad
    bottom left, Fire and Use bottom right, Menu / OK / Y / Weapon / Map in
    the top band, and Strafe left, Run and Strafe right in the bottom band;
  - **sound:** the WAD's sound effects mixed on a thread (16 channels,
    volume and separation) and streamed to aplay.  No music yet.
- **The data:** Freedoom 0.13.0's freedoom1.wad (BSD-3-Clause), pinned by
  the SHA-256 its signed CHECKSUM file gives.
- **The package:** `ui/apps/doom/build.sh`.  It carries both licences and
  SOURCE.txt; the repository also carries `doom-src-<version>.tar.gz`, the
  complete corresponding source, for the GPL.
- **On the iPad:** installed from the signed repository through the Store
  (10.8 MB download, 28.2 MB installed in RAM), opened from All apps.  The
  demo plays at full speed (45% of one core) with sound running.  Updated
  once.
- **Not checked by a finger:** playing it.  The controls are drawn and wired
  to multi-touch slots, but no finger has pressed them yet.

### Persistence, without touching the flash

- **`slate-state`** on the iPad exports or imports the user's state as one
  archive: Start's layout, calibration, weather place, app manifests, the
  Store's setting, installed apps (`--no-apps` leaves them out),
  Notes, Pictures and Music.  Wi-Fi networks are included only with
  `--with-wifi`, because they hold the keys.
- **`ui/scripts/state.sh`:**
  - `pull` stores it on the build machine (`devices/a5/build/k93/state/`,
    0700, not in git);
  - `push` restores it to a fresh boot;
  - `bake` puts it into the board's keep layer, so the next boot image
    starts with it; `bake --clear` takes it out.
- **Checked on the iPad:** pull; a note deleted (as a reboot would), then
  push brought it back; bake and clear left the keep layer's host key and
  calibration alone.

### Playtest fixes (2026-12-02)

- **Home did nothing.**  p105-keys grabs the buttons (EVIOCGRAB), so the UI
  never saw Home at all.  p105-keys now passes every press and release of
  Home to Slate OS over its control FIFO (`home 1` / `home 0`) while Slate
  OS runs, and the UI reads the gesture (`hal/keys.c`, `ui/home.c`):
  - **once** (decided 350 ms after the release): Start, from anywhere; an
    app that has the screen is ended;
  - **twice:** Recent apps;
  - **held** 600 ms: AURA (its placeholder until AURA is installed);
    p105-keys' rotation lock is skipped while Slate OS has Home;
  - **three times:** the way out, as before: ends the running app, or with
    none leaves for the console.  p105-keys' own Home x3 (task-killer) is
    unchanged.
- **Games cannot take Home:** p105-keys holds the buttons grabbed.  Checked
  on the iPad: another program's EVIOCGRAB on gpio-keys gets EBUSY.
- **After Doom, kernel messages drew over Slate OS** (Doom gives the
  console back to text when it ends): the UI takes it again on resume.
- **Games:** manifests take `type=game` and `cover=` (a PPM; slate-pkg
  makes it absolute).  All apps has Apps | Games tabs; the Games library
  is a grid of covers with Play, and Browse Games when there are none; a
  Games tile on Start (added once to an existing layout).  Doom 0.4.2 ships
  Freedoom's title picture as its cover.
- **Slate Store:** Discover, Apps (category chips), Games, Installed,
  Updates, Settings.  Index items take `type=game` (category=Games counts
  too, for older indexes).
- **Checked on the iPad,** by the control FIFO: once (Doom ended, Start
  back), twice (Recent), held (AURA), three times (out to the console);
  Play from the Games library; the empty library.  **Not yet with the
  physical button:** that needs a finger.

### The administrator, and apps without root (2026-12-02)

`docs/SECURITY.md` has the model, the checks and the recovery steps.
- **The password:** one administrator password, stored as salted Argon2id
  plus a SHA-512 crypt for root's `/etc/shadow`, never as plaintext.
  - Entry is masked, and the wait grows from the third wrong try.
  - It relocks on Home, on leaving Settings, and after 5 minutes untouched.
- **What it guards:** Terminal, developer settings, the install policy,
  and Store installs when that policy is on.
- **Apps run as `slate`** with `no_new_privs`; on the iPad, every
  privileged action was refused to them.
- **The console:**
  - With an administrator set, the console always starts at a password
    prompt.
  - Home ×3 and every other way out of the UI still work, and land there.
  - Recovery: ssh with a developer key, or the USB console, then
    `slate-admin reset --yes`.
- **Root's password was empty before this.** Now it is `*` (none works)
  until an administrator is set.

### Wallpapers and appearance (2026-12-02)

Settings → Personalisation → Wallpaper (`ui/src/ui/appearance.c`,
`wallpaper_ui.c`).
- **The library:** the Slate OS wallpaper, Black, and the pictures in
  `/home/slate/Wallpapers`, shown as thumbnails.
- **The preview:** full screen, with Fill, Fit or Centre and dimming from 0
  to 80%. Then Apply (Start changes at once, with no restart and no
  administrator) or Cancel.
- **Tiles:** opacity from 40 to 100%, each app's own colour or one of nine,
  and Restore default appearance.
- **Ways in:**
  - Photos: "Set as wallpaper"; Photos now opens PNG, JPEG and BMP too.
  - Files: tap a picture.
  - A URL: busybox wget over OpenSSL, so certificates are checked; 20 MB at
    most.
  - The Wi-Fi transfer page (`tools/slate-transfer.c`): an address and a
    6-digit PIN shown on the iPad, plain HTTP on your own network. It stops
    on leaving the screen, on Home, or after 15 minutes.
- **Decoding** is done by `tools/slate-image.c` (stb_image 2.30, pinned)
  **as the user `slate`**, under a 200 MB memory limit. Before it decodes,
  it checks:
  - the format by its first bytes;
  - at most 32 MB of file;
  - at most 8192 pixels a side, and 24 MP.
  Transparency is blended over black.
- **The cache:** the processed wallpaper is cached as raw XRGB in
  `/etc/cascadia-ui/wallpaper.bin`, which Start maps. Preferences are in
  `/etc/cascadia-ui/appearance.conf`. Both, and the library, are in
  `slate-state`.
- **Checked on the iPad:**
  - a 2400x1600 JPEG processed in 0.71 s;
  - a portrait PNG in Fill and Fit, with 32% dimming;
  - a BMP, and a PNG with transparency;
  - refused: a fake PNG, a header claiming 30000x30000, a wrong PIN, a
    wrong file type, and a self-signed certificate;
  - `../../etc/` in an upload's name reduced to a plain name;
  - an HTTPS download;
  - Black, tile colour and opacity, Restore default;
  - kept across a UI restart;
  - scrolling unchanged (13–14 ms a frame, 5 MB RSS).
- **Limit:** a truncated JPEG decodes with grey where the data stops, rather
  than being refused (stb_image is lenient).

### Boot splash and shutdown screen (2026-12-02)

`ui/tools/slate-splash.c` draws straight on the framebuffer, with no LVGL;
its pictures come from `make-assets.py`: the approved mark, and text in
Montserrat (OFL).
- **Boot:**
  - black, with the mark fading in over 0.8 s;
  - a progress bar driven by stage 2's real steps (`/run/slate-splash`:
    connections, devices, touchscreen, buttons, Wi-Fi, Bluetooth, Slate OS,
    waiting for the touchscreen);
  - the UI asks it to finish, it fades out (through AURA's greeting if
    Settings → AURA turned that on), and Start fades in from black.
- **Kept off the glass:**
  - the kernel's messages, by `quiet loglevel=3
    vt.global_cursor_default=0 logo.nologo` in the image's bootargs (the
    serial earlycon is unchanged);
  - stage 2's messages, by `dmesg -n 1`.
- **Diagnostic boot:** the console's output on the glass, no splash, as
  before. Any of these selects it:
  - Volume Up held as stage 2 starts;
  - `CASCADIA_BOOT=diagnostic ./cascadia k93 build`;
  - Settings → Security → Developer → Diagnostic boot.
  The kernel's earlier messages are replayed onto the glass.
- **Shutdown:** stage 2's way down starts `slate-splash --shutdown`
  ("Shutting down" / "Restarting into iOS").
  - It ignores the TERM and keeps the screen, even if the console is handed
    back.
  - The UI and its session see `/run/slate-shutdown` and leave the screen
    alone.
  - The KILL two seconds later ends it.
- **Without a UI** (no touchscreen, or `CASCADIA_UI=off`), the splash ends
  and gives the console back. It never stays more than 2 minutes.
- **Checked on the iPad:**
  - the stages, the greeting, and the handoff into Start;
  - the shutdown screen surviving SIGTERM and the UI's exit;
  - `--check-diag`.
  **Not checked:** a real boot of the new image (it needs Carbon and
  kDFU), so the quiet bootargs and the stage 2 steps are untested on a
  real boot.
- **Unchanged:** the Apple bootloader and iOS. Only Linux's own device tree
  bootargs changed.

### Web apps and YouTube Kids (2026-12-02)

`ui/docs/WEB.md` has the measurements.
- **The engine:** WebKitGTK 4.1 on Xorg (fbdev). Firefox and Chromium are
  not built for ARMv7.
- **Playback on the iPad:** 480p H.264 in real time (22–24 fps of 24, 83%
  CPU); 360p at about 25 of 30 fps. Software only: the A5's decoder has no
  Linux driver.
- **`slate-web`:**
  - one site, full screen, an https allowlist for the page and every frame;
  - no new windows, downloads or permissions;
  - certificates enforced;
  - an on-screen keyboard for text fields.
- **Web apps** are a Store package type (`type=web`). The UI runs them
  through its own `slate-web-session`; the browser runs as `slate`.
  **Web restrictions** (the allowlist) can be changed by the administrator
  only.
- **YouTube Kids** was installed, opened and drawn on the iPad. Past the
  parents' gate is the parent's to do.
- **The runtime (458 MB)** doesn't fit in RAM: it waits for storage, and
  until then it is served from the build machine over USB (read-only NFS).

### AURA v0.1 (2026-12-02)

`ui/docs/AURA.md` has the details.
- **The screen:** pure black, with an animated orb for idle, listening,
  thinking and speaking, and typing as the fallback.
- **The voice:** the five recorded lines are played in the background, and
  the microphone opens only after AURA's line, so it never hears itself.
- **Commands:** apps, brightness, volume, battery, time, sums, timers and
  alarms. The administrator's things go through the administrator's prompt;
  AURA runs no commands.
- **Offline speech recognition on the iPad:** PocketSphinx with a grammar
  of AURA's commands. It takes about 1 s and 7 MB while listening.
  Microphone capture works. Accuracy with a real voice is still to be
  tested.
- **Providers:** the Ollama interface is implemented; ElevenLabs is
  prepared and waits for an MP3 decoder.

### AURA v0.2: GPT-OSS and her own voice (2026-12-02)

`ui/docs/AURA.md` has the details.
- **The pipeline:** GPT-OSS answers what the local engine can't (Groq,
  0.32 s), with conversation context.
- **Her voice:** every answer is spoken in AURA's ElevenLabs voice,
  streamed as PCM (first sound in about 0.6 s) and cached. When ElevenLabs
  is unavailable or out of credits, answers stay as text with a note.
- **Settings:** spoken answers on or off, and voice volume.
- **The keys:** only on the running iPad, readable by the `aura` user
  alone. They are never in images, state, git or logs, and a search for
  them found them nowhere.

### AURA v0.3: hearing and understanding (2026-12-02, after the playtest)

`ui/docs/AURA.md` has the details.
- **Whisper Large V3 (Groq) is the online recogniser**, prompted for
  Australian English. Request audio is cleaned and normalised, and ends
  after about a second of quiet.
- **Silence, noise and unreliable transcripts are rejected.** Offline
  guesses are only offered for confirmation.
- **GPT-OSS gets validated native functions:** no shell, and the
  administrator rules unchanged.
- **Weather is grounded in fetched data:** it searches towns, suburbs,
  postcodes and coordinates, and has now, 24 hours and 7 days.
- **Checked end to end through the iPad's own microphone.**

## Next for v0.4

1. **Persistent storage on the iPad itself.**  Needs approval: the only
   storage is the NAND, and it is iOS's.
   - **First, read only:** this iPad's flash kind (raw NAND or PPN: the
     project's tools read the ID and nothing else) and its partition map.
   - **Then a written proposal, before any write:** a Linux volume in space
     iOS does not use (the mini's route shrinks iOS's Data partition
     through iOS's own tools).  It needs a backup and a restore path that
     have both been tested.
   - **Until then,** persistence is `state.sh`.
2. **Hosting the Store.**  Choose a host (GitHub Pages under the owner's
   account is the simplest: a repository holding the `repo-build.sh` output)
   and set `repo=https://...` in the image's `/etc/slate/store.conf`.
   Publishing needs the owner's go-ahead and account.  Moving the signing
   key off the build machine (an offline key, a rotation plan) comes before
   that.
3. **SDL2 apps.**  SDL2's Linux display paths need DRM/KMS (kmsdrm) or X11 or
   Wayland.  The iPad 2 has none of them for the panel: `card0` is the SGX's
   render device, with its connector disabled and no modes; the panel is
   simplefb.  Two routes:
   - **(recommended) a Slate framebuffer video driver for SDL2:** SDL's
     software renderer to `/dev/fb0`, SDL's own evdev input, and audio
     through the same aplay pipe.  A few hundred lines in a pinned SDL2
     2.30, built static into an SDK image.  Apps link it statically and
     ship as Store packages, the way Doom does.
   - **simpledrm in place of simplefb, then kmsdrm and Mesa.**  The
     project's SGX Mesa driver runs GL ES 2.0 on the mini, but nothing
     programs the display pipe.  It is heavier, and a kernel change to boot
     (Carbon, kDFU) and test.

   Then: an SDK (`slate-sdk` image: toolchain, SDL2, a package template) and
   a first SDL2 app as the test.
4. **Doom's music:** Doom's music is MUS played on an OPL chip.  It needs an
   OPL emulator (Nuked-OPL3, LGPL-2.1) and a sequencer, on the same mixer
   thread.
5. **A finger run of Doom and of the Store**, and a boot of the new image.
6. **Tag v0.4.0** when 2, 3 and 5 are done.
