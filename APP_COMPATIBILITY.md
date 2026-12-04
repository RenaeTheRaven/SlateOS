# Application compatibility — Slate OS, Android edition

**Two kinds of result, kept apart in every table: `Emulator` and `iPad`.**
The emulator (QEMU, the same `system.sfs`, kernel source and launcher as
the iPad build; an emulated Cortex-A15, a virtio screen and touch) answers
"does Android 8.1 on this kernel, drawn in software, install and start
this application?".  It does not answer how fast, how it feels under a
finger, whether it makes sound, or whether the iPad's Wi-Fi carries it.
The `iPad` rows are the physical iPad 2 (2026-12-03); section 5a is the
list of applications asked about for the tablet, each with what was seen
on it.

Three words, kept apart:

- **installs**: Android's package manager said `Success`.
- **launches**: its launcher activity started and the process was alive
  45 s later with no crash in logcat.
- **usable**: a person (or a screenshot read by one) saw it do what it is
  for.  `yes`, `partly`, or `untested` -- most rows are `untested`,
  because one night in an emulator does not make an application usable.

No mock applications, no web shortcuts: every row is the genuine APK from
its publisher's channel.

## 1. What decides whether an application can work here

| | this tablet | consequence |
|---|---|---|
| Android version | 8.1 (API 27) | An APK with `minSdkVersion` above 27 cannot be installed at all.  Google Play serves the newest release that still accepts API 27: for several big applications that is still the current one, for YouTube a frozen one from July 2025 (section 4) |
| CPU | ARMv7, 32-bit only | 64-bit-only applications cannot be installed |
| RAM | 468 MB, about 190 MB free at idle (emulator) | one mid-sized application in the foreground; background ones get killed |
| GPU | none: SwiftShader, GLES 2.0 on the CPU | GLES 2 applications start (two games seen drawing); GLES 3 / Vulkan ones cannot.  Speed on a 1 GHz A9 is not measured and should be expected to be poor in 3D.  The device must *declare* GLES 2.0 (`ro.opengles.version`): until it did, Play offered it almost nothing |
| Google Play Services | absent | applications that refuse to run without them (most Google ones, many games' sign-in, push notifications) will not work.  microG would need signature spoofing, a deliberate security hole: the owner's decision, not taken |
| WebView | Chromium 61 (2017) | applications that are a web page inside (and browsers built on it) meet sites that no longer support it.  Firefox (Fennec) brings its own current engine |
| video | software codecs only (the A5's decoder has no driver) | **iPad, measured:** H.264 at 240p, 360p and 480p plays at 30 frames a second with sound, 720p does not (about 9).  Applications that hand video to Android's decoder and a `SurfaceView` get this; one that draws video through GL itself (a browser's page, most likely) gets SwiftShader and will not |

## 2. Application stores

| store | state (emulator) |
|---|---|
| **F-Droid** 2.0.3 | Works end to end: index, catalogue, install by touch through Android's unknown-sources consent and the system installer, installed application starts (`shots/emulator-03..05`).  Its client filters to what the device can run |
| **Aurora Store** 4.8.4 (Google Play, no Google account) | Works: anonymous session, charts, application pages, download and install through the system installer -- **Facebook Lite installed from Google Play and starts** (`shots/emulator-09..12`).  Play itself decides what it offers this device: see section 4 |
| Neo Store, F-Droid Basic | install and start; not used further |
| Slate Store (own repository) | not built.  F-Droid's client can already take a second repository URL, which is what a "Slate Store" would be: an F-Droid-format repository on the computer.  Optional by the brief |

## 3. Measured

Columns from `apptest/results.tsv` (`android/apps/apptest.sh`) and, for
three games on the iPad, `android/apps/manual-results.tsv` (taken by hand);
notes from `android/apps/notes.tsv`; regenerate with `android/apps/matrix.py`.
Memory is the application's PSS 45 s after start, on its first screen.

| application | version | where | installs | launches | crashes | memory (PSS) | usable | notes |
|---|---|---|---|---|---|---|---|---|
| Aurora Store<br>`com.aurora.store` | 4.8.4 | Emulator | yes | yes | 0 | 41 MB | yes | Anonymous session accepted; Google Play's top charts and application pages load; installed Facebook Lite from Play through the system installer.  Play refuses some applications for this device profile (see below).  Source: F-Droid |
| Aurora Store<br>`com.aurora.store` | 4.8.4 | iPad | yes | yes | 0 | 45 MB | yes | iPad: an anonymous Google Play session works over the tablet's own Wi-Fi; it searches, shows what Play offers this device, downloads, checks each file's SHA and installs through Android's installer (`android/scripts/play-install.sh` scripts the taps).  Installed with it: Plants vs. Zombies (116 MB) and Subway Surfers (245 MB).  Its "Failed to verify downloaded files" on large downloads earlier in the day was the tablet's storage losing writes, not Aurora (STORAGE_ARCHITECTURE.md 2); since the repair, one large install out of one succeeded.  YouTube not retried.  PSS 44 MB |
| Calendar<br>`org.fossify.calendar` | 1.12.2 | Emulator | yes | yes | 0 | 33 MB | untested | Main screen |
| F-Droid<br>`org.fdroid.fdroid` | 2.0.3 | Emulator | yes | yes | 0 | 51 MB | yes | Repository index synced, catalogue browsed, an application installed from inside it (Android's unknown-sources consent, then the system installer) and started.  Source: f-droid.org |
| F-Droid<br>`org.fdroid.fdroid` | 2.0.3 | iPad | yes | yes | 2 | 54 MB | partly | iPad: installed with adb, started, its first screen and "Fetching app repositories" over Wi-Fi seen on the panel (shots/ipad-07-fdroid.png).  The 2 crashes counted are the launcher's own (a launcher bug of that hour, fixed), not F-Droid's.  First start took more than 10 s.  Installing from inside it by touch: not done on the iPad yet |
| F-Droid Basic<br>`org.fdroid.basic` | 2.0.3 | Emulator | yes | yes | 0 | 53 MB | untested | Starts; not taken further |
| Facebook<br>`com.facebook.katana` | 588.0.0.42.55 | Emulator | yes | yes | 0 | 235 MB | no | Installed from Google Play by Aurora Store (95 MB).  Still on its splash screen 100 s after start, at 235 MB -- half the tablet's memory.  While it started the low-memory killer took six background processes and System UI stopped responding (Android's "isn't responding" dialog).  No crash, but too heavy for 468 MB: use Facebook Lite |
| Facebook Lite<br>`com.facebook.lite` | 541.0.0.4.111 | Emulator | yes | yes | 0 | 66 MB | untested | Installed from Google Play by Aurora Store (installer=com.aurora.store, Meta's signature).  Starts to its log-in screen, portrait.  Not logged in: no account was used. |
| Fennec<br>`org.mozilla.fennec_fdroid` | 161.0.0 | Emulator | yes | yes | 0 | 108 MB | untested | Welcome screen (Firefox 161, its own Gecko engine: the route to a current web engine).  111 MB before any page; no page loaded |
| File Manager<br>`org.fossify.filemanager` | 1.6.5 | Emulator | yes | yes | 0 | 32 MB | untested | Stops at Android's storage-permission dialog, as it should; not taken further |
| FOSS Browser<br>`de.baumann.browser` | 23 | Emulator | yes | yes | 0 | 103 MB | partly | Android's WebView (Chromium 61, 2017) rendered a live HTTPS page.  Modern sites will increasingly refuse or misrender on a WebView this old |
| FOSS Browser<br>`de.baumann.browser` | 23 | iPad | yes | yes | 0 | 76 MB | yes | iPad: FOSS Browser 23 (F-Droid) on the system WebView (Chromium 61 of 2017): Wikipedia over HTTPS loaded, rendered and scrolled by touch events; PSS 86 MB.  Modern sites that need a newer engine will fail; not a browser for accounts |
| Gallery<br>`org.fossify.gallery` | 1.14.3 | Emulator | yes | yes | 0 | 34 MB | untested | Stops at the storage-permission dialog |
| KOReader<br>`org.koreader.launcher.fdroid` | v2026.07.1 | Emulator | yes | yes | 0 | 27 MB | untested | Stops at the storage-permission dialog |
| LibreTube<br>`com.github.libretube` | 32.1 | Emulator | yes | yes | 0 | 58 MB | untested | Starts; not taken further |
| Messenger<br>`com.facebook.orca` | 588.1.0.66.98 | Emulator | yes | yes | 0 | 64 MB | untested | Installed from Google Play by Aurora Store.  100 s after start Android's "isn't responding" dialog was over its start screen (65 MB, no crash).  On an emulated CPU that may be slowness alone; not taken further |
| Music Player<br>`org.fossify.musicplayer` | 1.8.6 | Emulator | yes | yes | 0 | 35 MB | untested | Stops at the storage-permission dialog; no audio device in the emulator |
| Music Player<br>`org.fossify.musicplayer` | 1.8.6 | iPad | yes | yes | 2 | 32 MB | untested | iPad: installed and started; the 2 crashes counted are the launcher's own (fixed), not the player's.  Nothing played with it yet |
| Neo Store<br>`com.machiav3lli.fdroid` | 1.3.3 | Emulator | yes | yes | 0 | 38 MB | untested | Starts; not taken further |
| NewPipe<br>`org.schabi.newpipe` | 0.29.3 | Emulator | yes | yes | 0 | 83 MB | partly | YouTube's trending feed loads with thumbnails.  Playback not tried (no audio device, software video decode on an emulated CPU would say nothing) |
| NewPipe<br>`org.schabi.newpipe` | 0.29.3 | iPad | yes | yes | 0 | 77 MB | yes | iPad: plays YouTube (Big Buck Bunny, Blender's channel) with sound.  H.264 through Android's software decoder: 240p, 360p and 480p at 30 frames a second with no audio underrun, embedded and full screen (360p full screen: 61% of the two cores; 480p: 78%).  Its default stream, 720p60, shows about 9 frames a second with gaps in the sound: choose 360p or 480p in the player, or Settings > Video and audio > Default resolution.  The owner saw and heard it ("360p is smooth") |
| Notes<br>`org.fossify.notes` | 1.7.0 | Emulator | yes | yes | 0 | 30 MB | untested | Main screen |
| Notes<br>`org.fossify.notes` | 1.7.0 | iPad | yes | yes | 0 | 26 MB | untested | iPad: installed and started (3.2 s), its main screen has focus |
| Plants vs. Zombies<br>`com.ea.game.pvzfree_row` | 3.19.0 | iPad | yes | no | 1 | - | no | iPad: 3.19.0 installed from Google Play by Aurora Store.  It creates its OpenGL ES context on the GPU (after the driver gained 5-6-5 configs), then stops in its own start-up: `com.ea.blast.NotificationAndroid.RegisterApplicationForNotifications` reads the first entry of an empty list, after logging that it "requires the Google Play Store, but it is missing".  It needs Google Play Services, which this build does not have by decision; not worked around |
| Puzzles<br>`name.boyle.chris.sgtpuzzles` | 2025-09-12-1919-23762278-fdroid | Emulator | yes | yes | 0 | 43 MB | partly | Game chooser with all puzzles drawn; also ran from an adoptable (detachable) volume.  No puzzle played |
| RetroArch<br>`com.retroarch` | 1.22.2 | Emulator | yes | yes | 0 | 24 MB | untested | Its own storage-permission prompt; no core loaded, GL menu not reached |
| Shattered Pixel Dungeon<br>`com.shatteredpixel.shatteredpixeldungeon` | 4.0.3 | Emulator | yes | yes | 0 | 81 MB | partly | A GLES 2 game (libGDX): title screen and menu rendered by SwiftShader on the CPU.  Frame rate on the emulator means nothing; on a real A9 expect it to be low.  Not played |
| Shattered Pixel Dungeon<br>`com.shatteredpixel.shatteredpixeldungeon` | 4.0.3 | iPad | yes | yes | 0 | 42 MB | partly | iPad: draws with the GPU (Mesa `sgx`, GLES 2): title screen at 28 frames a second (image 28; 22 before the copy had its own thread), 30 in the dungeon (SwiftShader: 0.2 frames a second); the picture is right; touch chooses a hero, starts a game and moves him; left and returned to twice; its music plays through Android's MP3 decoder.  Starts in 2.2 s.  Not played beyond the first room.  PSS 43 MB |
| Spotify<br>`com.spotify.music` | 9.2.4.2659 | Emulator | yes | yes | 0 | 99 MB | untested | Installed from Google Play by Aurora Store.  Starts to its log-in activity, no crash, 99 MB.  The screen cannot be captured (the application marks it secure) and no account was used, so nothing past that is known |
| Subway Surfers<br>`com.kiloo.subwaysurf` | 3.72.10 | Emulator | yes | yes | 0 | 160 MB | untested | Installed from Google Play by Aurora Store (245 MB).  Unity, GLES 2 through SwiftShader: splash, then the loading screen with its artwork at 8% after three minutes of emulated CPU; no crash.  Not waited out, not played.  It asks Google Play Games for sign-in, which is absent |
| Subway Surfers<br>`com.kiloo.subwaysurf` | 3.72.10 | iPad | yes | yes | 0 | 270 MB | no | iPad: 3.72.10 installed from Google Play by Aurora Store (245 MB, its SHA check passed).  Unity 2022.3 on the GPU (Mesa `sgx`): splash and the loading screen in full colour, portrait (Android turns the display: hold the tablet upright), 2.5 frames a second while loading.  **It never gets past loading: memory.**  At 42% it held 277 MB (PSS); at 93%, six minutes in, 74 MB resident and 233 MB in zram, the 320 MB of compressed swap full, load 24, and no further progress in three minutes.  A second try with 512 MB of zram ended with the tablet resetting about a minute in (cause not known: no log survived).  Too large for 468 MB |
| Termux<br>`com.termux` | 0.119.0-beta.3 | Emulator | yes | yes | 0 | 81 MB | partly | Bootstrap unpacked, shell prompt up with its extra-keys row and the on-screen keyboard.  No command typed |
| VLC<br>`org.videolan.vlc` | 3.7.2 | Emulator | yes | yes | 0 | 63 MB | untested | Onboarding screen.  Playback not tried |
| VLC<br>`org.videolan.vlc` | 3.7.2 | iPad | yes | yes | 0 | 56 MB | partly | iPad: plays a local H.264 file with sound, decoded by its own ffmpeg (3 threads) and drawn with OpenGL ES 2 on the GPU (Mesa `sgx`), colours right: 16 frames a second at 360p, 14 at 480p full screen, 68-77% of the two cores, PSS 86-94 MB.  Watchable, not smooth: NewPipe's path (Android's decoder, the CPU composer) gives 30.  First start 11.8 s.  Network streams not tried |
| Wikipedia<br>`org.wikipedia` | r/50619-r-2026-11-18 | Emulator | yes | yes | 0 | 54 MB | untested | Onboarding screen with its artwork |
| YouTube<br>`com.google.android.youtube` | 20.26.40 | Emulator | yes | no | 0 | 63 MB | no | Installed from Google Play by Aurora Store (the last release Play offers Android 8.1, July 2025).  Its process runs but it shows no window: "GooglePlayServices not available due to error 9".  Needs Google Play Services.  Use NewPipe or LibreTube |
| YouTube<br>`com.google.android.youtube` | 20.26.40 | iPad | yes | yes | 0 | 100 MB | no | iPad: 20.26.40 installed from Google Play by Aurora Store, first attempt (the store on block devices).  Started from the launcher its process runs (102 MB) and **never shows a window**: the launcher stays in front, no crash is logged, and its log repeats `GoogleApiAvailability: GMS core API Availability. ConnectionResult=9` -- Google Play Services is not on this build (APP_COMPATIBILITY.md 5a).  Nothing was done to get around it.  NewPipe is the YouTube client here |

## 4. What Google Play offers this device

Read from Aurora Store's pages in a fresh anonymous session
(`shots/emulator-14,15-*.png`).  "Offered" means Play named a version and
a download for this device profile (Android 8.1, armeabi-v7a, GLES 2.0);
it says nothing about whether the application then works.

| application | Play's answer | taken further? |
|---|---|---|
| Facebook Lite | 541.0.0.4.111, 3.7 MB | installed, starts to log-in |
| YouTube | 20.26.40 (8 Jul 2025), 75 MB | installed; no window without Google Play Services |
| Spotify | 9.2.4.2659, 74 MB | installed; log-in activity |
| Subway Surfers | 3.72.10, 245 MB | installed, emulator and iPad; on the iPad it draws its loading screen with the GPU and runs out of memory before the menu |
| Facebook | 588.0.0.42.55, about 95 MB | installed; splash screen at 235 MB, memory pressure, System UI not responding |
| Messenger | 588.1.0.66.98, about 100 MB | installed; start screen under a "not responding" dialog |
| TikTok | 48.0.4, 216 MB | offered; not installed |
| Plants vs. Zombies (`com.ea.game.pvzfree_row`) | 3.19.0, 116 MB | installed on the iPad; stops at start: it requires Google Play Services |
| Angry Birds 2 (`com.rovio.baba`) | no version for this device | reason not established (newer Android or GLES 3 are the likely ones) |
| Minecraft | 1.26.66.1, 1.1 GB, **paid** | not bought, not attempted |
| Terraria | **paid** | not bought, not attempted |
| Spotify Lite, Angry Birds (classic) | page empty: not in Play's catalogue as asked | -- |

**A finding worth keeping.**  The first time these were asked, Play
offered *none* of them except Facebook Lite, and answered "App not
supported" for Spotify (`shots/emulator-13`).  The cause was ours: the
build declared no OpenGL ES version (`reqGlEsVersion=0x0`), and Play
filters on it.  With `ro.opengles.version=131072` and a new session the
table above is what came back.

Paid applications: Aurora Store can download what a Google account has
bought if the owner logs in with that account.  That is the owner's
account and the owner's decision; nothing here bypasses a purchase, a
licence check or DRM, and nothing will.

## 5. The applications asked about

| asked for | status (emulator unless it says iPad) |
|---|---|
| YouTube | The official application **does not work** (Google Play Services).  **NewPipe** shows YouTube's feed with thumbnails; LibreTube starts.  **On the iPad NewPipe plays YouTube with sound at 30 frames a second at 240p, 360p and 480p** (H.264, chosen in its player; its default 720p60 is too much) |
| Facebook | **Facebook Lite** installs from Play and starts to its log-in screen.  Facebook proper installs but is too heavy (235 MB on its splash screen, the system short of memory) |
| Messenger | installs from Play; its start screen came up under a "not responding" dialog in the emulator; not taken further.  Expect no push notifications without Google Play Services even if it runs |
| TikTok | offered by Play (216 MB); untested.  Video-heavy on a CPU with no hardware decoder: do not expect much |
| Spotify | installs from Play, starts to log-in; untested beyond (needs an account) |
| VLC | 3.7.2 (F-Droid).  **iPad:** plays a local H.264 file with sound, drawn with the GPU: 16 frames a second at 360p, 14 at 480p -- watchable, not smooth; NewPipe is the better player here |
| Minecraft | paid, not bought, not attempted.  1.1 GB against 468 MB of RAM (Subway Surfers, a quarter of that, already does not fit): do not expect it to run |
| Angry Birds | the classic is not in Play; Angry Birds 2 is not offered to this device |
| Plants vs. Zombies | **iPad:** 3.19.0 installs from Play; it gets its GL context on the GPU and then stops in its own start-up, which requires Google Play Services.  Does not run, and nothing was done to make it |
| Subway Surfers | **iPad:** 3.72.10 installs from Play and draws its splash and loading screens with the GPU, in colour, in portrait.  It needs more than 300 MB and stops making progress at 93% of loading with the compressed swap full.  Does not run on this tablet |
| Terraria | paid, not attempted |
| RetroArch | installs (F-Droid), starts to its permission prompt; no core tried |
| general | F-Droid's catalogue is the dependable ground: file manager, notes, calendar, gallery, music, browser, e-reader, terminal, Wikipedia, puzzles all install and start |

## 5a. On the iPad: the Phase 2 list

Tested on the iPad itself, 2026-12-03.  "Runs" means a person could use it
for what it is for; the measurements are in section 3 and in
`/mnt/development/SlateAndroid/ipad-runs/20261203-*`.

| application | version, source | installs | starts | usable | memory | what was seen |
|---|---|---|---|---|---|---|
| NewPipe | 0.29.3, F-Droid | yes | yes | **yes** | 77 MB | YouTube with sound, 30 frames a second at 360p (the default set here) and 480p; 720p is beyond the CPU |
| F-Droid | 2.0.3, f-droid.org | yes | yes | partly | 54 MB | starts, fetches its repositories over Wi-Fi; installing from inside it by touch not done on the iPad |
| Aurora Store (Google Play without an account) | 4.8.4, F-Droid | yes | yes | **yes** | 45 MB | searches Play, downloads, verifies and installs (two games below) |
| VLC | 3.7.2, F-Droid | yes | yes | partly | 56-94 MB | local H.264 with sound at 14-16 frames a second, drawn with the GPU; NewPipe's player is the smooth one |
| a lightweight browser: FOSS Browser | 23, F-Droid | yes | yes | **yes**, for simple sites | 76-86 MB | Wikipedia over HTTPS, scrolling.  The engine is the system WebView of 2017: newer sites will fail, and it is not safe for accounts |
| Shattered Pixel Dungeon (the lightweight OpenGL game used as the GPU test) | 4.0.3, F-Droid | yes | yes | partly | 43 MB | 28-30 frames a second on the GPU (0.2 without it); touch works: a game started and the hero moved; not played beyond the first room |
| Plants vs. Zombies | 3.19.0, Google Play | yes | **no** | no | -- | gets a GL context on the GPU, then its own start-up fails: it requires Google Play Services |
| Subway Surfers | 3.72.10, Google Play | yes | yes | **no** | 277 MB and rising | loading screen drawn with the GPU; out of memory before the menu |
| YouTube (official) | 20.26.40, Google Play | yes | its process starts; **no window** | no | 102 MB | on the iPad as in the emulator: the launcher stays in front while the process logs "GMS core API Availability. ConnectionResult=9" -- it waits for Google Play Services, which this build does not have.  NewPipe is the YouTube client here |
| YouTube Kids | -- | not attempted | -- | no (expected) | -- | Google's own application: the same dependence on Google Play Services as YouTube.  Not looked up in Play; nothing tried |
| Netflix | -- | not attempted | -- | no | -- | needs Widevine and a certified device (below).  Nothing tried |
| Angry Birds | -- | not available | -- | -- | -- | the classic is not in Play's catalogue; Angry Birds 2 is not offered to this device (emulator session) |
| Minecraft | 1.26.66.1, 1.1 GB, paid | not bought, not attempted | -- | no (expected) | -- | several times what Subway Surfers needs |

**Why the Google and DRM applications stop here, and what is not done
about it.**

- *Google Play Services.*  YouTube, YouTube Kids, Plants vs. Zombies (for
  its notifications) and most applications from large publishers call
  into Google Play Services at start.  This build has none: Google
  licenses them to certified devices.  The substitute (microG) needs the
  system to let it pose as Google's package -- signature spoofing -- and
  that is not in this build, by the owner's decision.
- *Widevine.*  Netflix and other paid video services deliver their films
  encrypted for a Widevine module provisioned by the device's maker.  This
  tablet has no such module and no keys.  There is no legitimate way to
  add one, and none has been looked for.
- *Device certification (SafetyNet / Play Integrity).*  The same services
  check that the device is a certified one with a locked boot chain.  This
  is a userdebug build on a tablet booted through a jailbreak; it would
  not pass, and nothing here tries to make it.
- *Older versions.*  Publishers' older releases that predate these
  requirements are not offered by Google Play to a new session, and no
  other source used here carries them with a verifiable origin.  F-Droid's
  archive does keep old versions of its own applications (how NewPipe,
  VLC and the others can be matched to Android 8.1).  For proprietary
  applications an old APK is only legitimate if it comes from the owner's
  own purchase or backup; none was available.

## 6. Not established by any of this

- On the iPad, every application that has no `iPad` row: run
  `SERIAL=10.55.0.2:5555 TARGET=ipad android/apps/apptest.sh APK`
  (`/mnt/development/SlateAndroid/apks/`).
- Battery and heat under any of these; a game played for more than a
  minute; sound in games other than Shattered Pixel Dungeon's music.
- Behaviour after log-in, for every application that has one.
- Behaviour under memory pressure with several applications open.
- Whether SwiftShader on an A9 makes any GLES game playable.  The honest
  expectation is that 2D ones might be and 3D ones will not, until the
  SGX543 has an Android driver (HARDWARE_SUPPORT.md, Phase 5).

## 7. Where the APKs came from

- **f-droid.org**: `android/apps/fdroid-fetch.py` checks the repository
  index's signing certificate against F-Droid's published fingerprint and
  each APK's SHA-256 against the index
  (`/mnt/development/SlateAndroid/apks/MANIFEST.tsv`).
- **Google Play**, through Aurora Store's anonymous session, downloaded on
  the device and installed by Android's own installer, which verifies each
  APK's signature.
- Nothing from APK mirrors.  Older releases of applications that Play no
  longer offers exist on such sites; whether to trust one is the owner's
  decision, and none was used.
