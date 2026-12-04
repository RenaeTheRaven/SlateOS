# Slate OS, Android edition: Alpha 0.1

Release notes.  2026-12-04.

Android 8.1 (Go) on the iPad 2 Wi-Fi, started from iOS and leaving iOS in
place.  An alpha: a research system for people who will build it
themselves and can recover an iPad.  **One iPad** (iPad2,1, K93AP,
iOS 9.3.5) was used for everything called "on the iPad" below.

- Source: the tag `v0.1.0-alpha`.  **No images are published**: the
  release is source, to be built (BUILD_INSTRUCTIONS.md).  A built system
  needs firmware made from your own device's IPSW, which cannot be
  distributed.
- Nothing experimental was added for the release; experiments are under
  `android/experimental/` and are not in the image.

## 1. What this release is

| | |
|---|---|
| system image | AOSP 8.1.0_r81, `slate_k93-userdebug`; SquashFS, 64 KiB blocks, 192 MiB |
| kernel | Project Cascadia's Linux for the A5 (pinned in `UPSTREAM`) with the Android edition's changes |
| where it starts from | the iPad's own flash, from files iOS put there (220 MiB on System), or a computer's store over the cable |
| what every start needs | iOS, the Carbon jailbreak applied by hand, then Home once |
| what it leaves alone | iOS, the partition table, the boot chain.  Slate OS does not write the flash |

## 2. Results, by where they were seen

The documents use four words (CONTRIBUTING.md), and so does this list.
A result from the emulator says nothing about the iPad's speed, its CPU
or its hardware.

### 2.1 Verified: on the iPad

| | result | when |
|---|---|---|
| start with the cable out | four of five tries on the release image: the hand-over runs after the jailbreak, the store is the flash, Android's boot completes 55-59 s after the kernel starts; no crash in Android; Wi-Fi up.  The fifth: the loader crashed iOS, which restarted itself | 2026-12-04, section 3 |
| image integrity | the image files read back through the flash reader are byte for byte the build's (SHA-256) | 2026-12-04 |
| applications | F-Droid, NewPipe, VLC, Aurora Store, FOSS Browser, Shattered Pixel Dungeon install and start; APP_COMPATIBILITY.md section 5a says how usable each is, and which do not work | 2026-12-03 |
| YouTube in NewPipe, from the flash | 360p 30.0-30.3 frames a second, 480p 29.9-30.1, no audio underrun.  720p60: about 12 frames a second by the owner's eye: not usable | 2026-12-04 |
| OpenGL ES 2.0 on the GPU | Shattered Pixel Dungeon at 30 frames a second | 2026-12-03 |
| application switching, from the flash | 74-76 s for the test round (128-142 s with the previous image) | 2026-12-04 |
| Wi-Fi | joins WPA2; a bus fault is detected and repaired, and the chip restarted when it must be; eight restarts in a row clean | 2026-12-04 |
| battery, cable out | 480p video 708 mA (about 9 h from full by the gauge), idle 466 mA (14 h), asleep 410 mA (16 h); measured over 30 minutes | 2026-12-04 |
| sleep and wake | Power: dark; Power: back, touch and Wi-Fi working, after 15 minutes, and again after a short sleep on a later start | 2026-12-04 |
| charging | from a computer's port: about 0.5 A, and at 100% the current falls to zero | 2026-12-04 |
| filesystem repair before mounting | the computer's store cut under load: 53 of 53 promised files whole | 2026-12-03 |
| the installation through iOS, and the way back | every step in IOS_MODIFICATIONS.md was run, and the removals rehearsed | 2026-12-03, 04 |

HARDWARE_SUPPORT.md has every device row with what "verified" rests on
(read back from the tablet, or seen by the owner).

### 2.2 Emulator only (QEMU; the hardware is a stand-in)

- Most of the application table (APP_COMPATIBILITY.md section 3): 26
  applications were measured there.  Only those in its section 5a
  ran on the iPad.
- Simulated power cuts of Android's data filesystem (1,782 cuts,
  `android/storage/`), and damage beyond a journal replay.  On the iPad
  one real cut of the computer's store was tested.
- Adoptable (private) volumes; `/sdcard` through FUSE.
- The store on plain block devices (the `none` store kind).
- What Android writes, and how much (STORAGE_ARCHITECTURE.md 11.4).

### 2.3 Built, never run

- USB as Android would use it (the gadget stays with the outer Linux);
  the clock without a network.

### 2.4 Not done

- Bluetooth, cameras, sensors, rotation, USB host, sound recording in
  Android (the kernel drives the hardware; Android's side is not written).
- Hardware video decoding and encoding.
- Writing the iPad's flash.

## 3. The release tests (2026-12-04, on the iPad)

Evidence: the tablet's own records, read over the cable afterwards.

| test | result |
|---|---|
| starts with the cable out | see the table at the end of this section |
| NewPipe 360p / 480p from the flash | 30 frames a second, no audio underrun |
| battery, sleep, wake, charging | section 2.1 |
| crash log after each start | empty |

Starts with the cable out, on the release image, each read from the
tablet's own record after the cable went back
(`ipad-runs/20261204-release/`, not published):

| | hand-over | store | boot completed | crashes in Android |
|---|---|---|---|---|
| 14:40 | by the daemon | the flash | 55 s after the kernel | 0 |
| 15:31 | **failed**: iOS panicked inside the loader (`kloader`) and restarted itself; the next tap met the hand-over's 10-minute guard and did nothing | -- | -- | -- |
| 15:45 | by the daemon | the flash | 59 s | 0 |
| 16:02 | by the daemon | the flash | 58 s | 0 |
| 16:16 | by the daemon | the flash | 56 s | 0 |

**Four of five.**  Over the life of the installation iOS's panic reports
name the loader twice in about 18 runs (2026-12-03 23:05 and the one
above).  iOS comes back by itself and nothing is lost; INSTALL.md says
what to do then.  Before the 14:40 start two tries were abandoned: one
was the jailbreak's own exploit failing (a panic in WebKit), the other
was given up while the hand-over was still waiting for iOS to settle.

## 4. Known limitations

**Storage**
- Started from the flash, **nothing Android writes survives power-off**:
  its data is in memory (256 MB at most) over a read-only seed.  No driver
  writes the iPad's flash; STORAGE_ARCHITECTURE.md has the requirements,
  the research, the hardware's limits and what is unsolved.
- With the computer's store on the cable, data persists; the store is
  read at 7 MB/s, and a large write while a film plays can cost it a
  second or two of sound.
- The installation needs about 220 MiB on iOS's System partition, which
  on the test iPad meant removing 48 unused keyboard dictionaries (backed
  up; restorable).  System is left with about 10 MiB free.

**Starting**
- Needs a jailbroken iOS and a tap at every start; the jailbreak is
  semi-untethered and its exploit does not always succeed first time.
- **The loader that hands over from iOS (`kloader`) sometimes crashes
  iOS instead**: twice in about 18 runs on the test iPad.  iOS restarts
  by itself; the hand-over then keeps iOS for 10 minutes, and the start
  has to be made again after that (INSTALL.md, "When a start fails").
- After the tap the hand-over waits for iOS to settle: about a minute as
  a rule, several minutes at worst, with nothing on the screen to say so;
  iOS's auto-lock in that time looks like the hand-over's dark screen
  and is not.
- The screen stays dark after the hand-over until Home is pressed.

**Performance**
- 468 MB of RAM: one large application at a time; an application that
  needs 300 MB of its own does not load.
- Video is decoded on the CPU: 480p at 30 frames a second is the ceiling;
  720p plays at half its rate or less; 1080p does not.
- Applications' ordinary windows are drawn on the CPU.  No OpenGL ES 3,
  no Vulkan, no `TextureView`/`SurfaceTexture`.  A screenshot takes 10 s.
- An application's first start after its files have left memory takes
  7-11 s.

**Power**
- No suspend: asleep the tablet still draws 410 mA; a full battery lasts
  about 16 hours asleep, about 9 playing video.
- The gauge's "Full" status lags behind the level.

**Android**
- December 2017 security patch level, a 2017 WebView, SELinux permissive,
  a `userdebug` build, no verified boot, no encryption.  **Not for
  accounts or data that matter, or content you do not trust**
  (SECURITY.md).
- No Google applications or services, no Widevine, not a certified
  device: applications that need them do not work, and nothing here tries
  to make them (no microG, no signature spoofing).
- Every application is scheduled as a foreground one; per-application
  data accounting and limits do not work.
- Telephony's packages are present (applications ask them questions) on
  a tablet with no telephone.

**Hardware not used by Android**: Bluetooth, cameras, sensors, rotation,
USB host, the hardware video decoder.

**One unexplained event**: on 2026-12-03 the tablet fell back to iOS a
minute into a large game's start during a memory test.  Not seen since.

## 4a. Found after the release (2026-12-04, the same evening)

The tag `v0.1.0-alpha` is as it was; these are corrections and known
issues recorded since.

- **The instructions said the wrong thing about the screen.**  After the
  Home press nothing is drawn until Android's boot animation, roughly
  half a minute: this release's kernel starts without text.  The tag's
  INSTALL.md says "white text on black", and its RECOVERY.md says to
  restart after 30 s of darkness; both are corrected on `main`.  A start
  was lost to this: the tablet was restarted, as instructed, while it
  was starting.
- **Known issue: the loader can refuse to hand over**, printing "failed
  to get kernel_base" and leaving iOS running.  Seen on both tries made
  in one iOS session (one that had been jailbroken again after the
  hand-over's guard had kept iOS); not seen in any other.  Not
  investigated.  The way out is the usual one: restart iOS, tap
  Jailbreak.
- Planned for Alpha 0.2: something on the screen from as early in the
  start as possible (ROADMAP.md).

## 5. Not verified

- A full battery discharge, a charge from empty, a wall charger.
- A second iPad, another iOS version, the iPad 2's 3G models.
- Cascadia's firmware step (`./cascadia k93 firmware`) from a fresh
  clone, and so a boot of an image built wholly from a clone.
- A build on a second computer.

## 6. The build, from a fresh clone of the repository

From GitHub, on the developer's computer, with an empty AOSP tree and
compiler cache (the sequence is at the top of BUILD_INSTRUCTIONS.md):

| | |
|---|---|
| tests | the UI's pass; 10 of 11 Python tests pass.  The eleventh is Cascadia's and needs a decrypted boot loader from an IPSW as its input: not run |
| the build container, from its Dockerfile with no cached layer | builds |
| the Linux shell; flash tools; kernel and boot bundle | build |
| the GPU driver for Android | byte for byte the development build |
| AOSP 8.1.0_r81, 13 patches | built in 41 minutes; 1393 of the 1395 files in `/system` are byte for byte those of the image on the iPad |
| the two that differ | `build.prop` (the build's date and host) and `adbd`: 27 bytes, which are the build number inside its version string, and the build ID and debug-link checksum that follow from it |

## 7. Documents

| | |
|---|---|
| [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md) | building everything |
| [INSTALL.md](INSTALL.md) | on the cable, and installed to start on its own |
| [RECOVERY.md](RECOVERY.md) | the way back from every step |
| [IOS_MODIFICATIONS.md](IOS_MODIFICATIONS.md) | every change made to iOS on the test iPad |
| [HARDWARE_SUPPORT.md](HARDWARE_SUPPORT.md), [APP_COMPATIBILITY.md](APP_COMPATIBILITY.md) | what works, and where it was seen |
| [STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md), [VIDEO_ACCELERATION.md](VIDEO_ACCELERATION.md), [STANDALONE_INSTALL_PROPOSAL.md](STANDALONE_INSTALL_PROPOSAL.md) | the research, and what is blocked |
| [SECURITY.md](SECURITY.md), [CONTRIBUTING.md](CONTRIBUTING.md), [NOTICE.md](NOTICE.md) | security, contributing, licences |
| [ANDROID_DEVELOPMENT.md](ANDROID_DEVELOPMENT.md) | the log, with dates |
