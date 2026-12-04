# Release preparation — Slate OS, Android edition

Written 2026-12-03.  **Nothing has been published or pushed.**  This is the
list of what a public release would consist of, what must stay out of it,
and what is still open.  The decision to publish is the owner's.

Companion documents: `BUILD_INSTRUCTIONS.md` (building, booting, recovery
milestones), `HARDWARE_SUPPORT.md`, `APP_COMPATIBILITY.md`,
`STORAGE_ARCHITECTURE.md`, `STANDALONE_INSTALL_PROPOSAL.md`,
`ANDROID_DEVELOPMENT.md` (decisions and the dated log), `android/gpu/README.md`.

## 1. What a release is

**Source only.**  The branch `android-experimental`: the device tree
(`android/device/slate/k93`), the patches to AOSP (`android/patches`, 13)
and to Mesa (`android/gpu/patches`, 4), the scripts, the documents.  From
it and from public sources anyone can build the same images.

**Not in a release, ever:**

| what | why |
|---|---|
| a system image built with the GPU pack inside, or the pack itself | Apple-derived data |
| `sgx543.fw` (the GPU's microkernel), Wi-Fi / Bluetooth / camera firmware, iBSS / iBEC, anything from an IPSW | Apple's and Broadcom's; each owner extracts them from the IPSW for their own device |
| `data.img`, anything under `private/` | the owner's accounts, Wi-Fi keys, application data |
| APKs | applications come from their own repositories (F-Droid, Google Play through Aurora Store), on the tablet |

A system image **without** the pack (`/vendor/etc/sgx2d` holding only its
README) contains no Apple code and could be published as a convenience;
it still needs the kernel bundle, which carries the firmware above.  So
in practice: source, and a build.

## 2. Reproducing the build

Pinned inputs:

| input | version | where it is pinned |
|---|---|---|
| AOSP | `android-8.1.0_r81`, product `slate_k93-userdebug` | `android/scripts/build.sh` |
| build container for AOSP | Ubuntu 18.04, OpenJDK 8 | `android/docker/Dockerfile` |
| Mesa | 26.1.8, commit `0fadfea4f394211946f308458f614839ef253ee8` | `android/gpu/build.sh` |
| Android NDK | r27c (SHA-1 `090e8083a715fdb1a3e402d0763c388abb03fb4e`) | `android/gpu/build.sh` |
| libdrm | 2.4.123 (Meson wrap in Mesa) | Mesa's tree |
| kernel | Linux 6.12 with this port's patches, the Android edition's configuration | `./cascadia k93 build` with `CASCADIA_EDITION=android` |
| outer Linux | Alpine 3.24 | the port's bundle builder |

Order: `android/scripts/build.sh sync`, `image`; `android/gpu/build.sh`;
`android/scripts/build.sh build`; the kernel and bundle; `store.sh images`.
`BUILD_INSTRUCTIONS.md` has each step with its pitfalls.

Not yet checked: that two builds of the same commit give byte-identical
images (AOSP 8.1 embeds build dates), and a build on a second machine.

## 3. Firmware and other proprietary data: where each comes from

All from the IPSW for the owner's own iPad (iOS 8.4.1 for K93AP), by the
Linux edition's tools; none is in the repository.

| piece | used for | how it is obtained | where it goes |
|---|---|---|---|
| iBSS, iBEC (patched) | the boot chain | `./cascadia a5 firmware` (`devices/a5/tools/k93-firmware.sh`) | the boot bundle |
| `sgx543.fw` | the GPU's microkernel | the same | `/lib/firmware/apple` in the outer Linux |
| the GPU pack (`sgx2d`) | the Mesa driver's template frame and per-frame data | `./cascadia a5 dev gpu`: computed from the decrypted kernelcache (run in an emulator on the computer) and one template from iOS's GL driver (`devices/a5/docs/GPU.md`) | `<store>/gpu/sgx2d`, bound at `/vendor/etc/sgx2d` |
| BCM4329 Wi-Fi firmware and NVRAM, Bluetooth patchram | Wi-Fi, Bluetooth | `./cascadia a5 firmware` | `/lib/firmware/brcm` |
| the camera ISP's firmware | cameras (unused by Android so far) | the same | `/lib/firmware/apple` |

The Android edition adds no extraction of its own.

## 4. Licences and attribution

| component | licence | how it is used here |
|---|---|---|
| this repository's own files (device tree, scripts, HALs, documents) | as the repository: GPL-2.0 (`LICENSE`) | -- |
| Linux kernel and the port's drivers | GPL-2.0 | built from source with the port's patches |
| Android Open Source Project 8.1 | Apache-2.0 for most; GPL/LGPL/BSD/MIT parts under their own (`NOTICE` files in the tree, collected in the image as `/system/etc/NOTICE.html.gz`) | fetched from Google; our changes are patches |
| patches under `android/patches` | the licence of the file each one changes | -- |
| Mesa | MIT | fetched; the port's driver and `android/gpu/patches` are MIT, as Mesa's |
| libdrm | MIT | built into Mesa's library |
| SwiftShader (as in AOSP 8.1) | Apache-2.0 | the fallback GL |
| Alpine Linux (outer Linux) | per package | the port's bundle |
| Android NDK toolchain | per component (LLVM: Apache-2.0 with LLVM exception) | build tool only; its C++ run time is linked statically into the Mesa libraries |

Credits owed in any release: the Android Open Source Project; the Mesa
project; the SwiftShader authors; the checkm8 and kloader authors and
Legacy iOS Kit (boot chain, as credited in `devices/a5/README.md`);
crystal-lized for the NAND findings the port builds on; the F-Droid,
NewPipe, VLC, Aurora Store and Shattered Pixel Dungeon projects, whose
applications were the tests.

"Android" is a trademark of Google; this is not a Google-certified device
and does not include Google's applications or services.

## 5. Benchmarks (the iPad itself, 2026-12-03)

| what | result | evidence |
|---|---|---|
| start of Android to the launcher, images over NFS and loop devices / as network block devices | 42-48 s / 39 s | log |
| 660 MB written to `/data` and read back (SHA-256), applications running | intact; no storage error in the kernel log | `ipad-runs/20261203-storage` |
| composer, a small update (cursor, a typed letter) | 0.04-0.08 ms | `ipad-runs/20261203-partial` |
| YouTube in NewPipe, H.264 software decoding: 240p / 360p / 480p | 30 frames a second; 40% / 52% / 71% of the two cores (embedded) | `ipad-runs/20261203-video` |
| the same, full screen, 360p / 480p | 29.9 / 29.8 frames a second; 61% / 78% | the same |
| 720p60 | about 9 frames a second, audio gaps | the same |
| a live stream (HLS) in NewPipe: image 28, the player takes 720p / image 29, the decoder declared for 480p30 | 9.5-25 frames a second, 84-96% busy / 29.7 frames a second, 72% busy, no underrun | `ipad-runs/20261203-perf/regression-after-reboot.txt` |
| a local H.264 720p30 file, Android's software decoder | 15.9 of 30 frames a second; 94% of the two cores | `ipad-runs/20261203-perf/h264-720p30-local.txt` |
| YouTube at 360p for 30 minutes (image 28) | 29.8-30.2 frames a second in every window, no audio underrun, 30.5-30.9 C at the battery | `ipad-runs/20261203-perf/newpipe-360p-30min.txt` |
| the same with the player's controls fading in and out | 29.8 frames a second, no underrun | `newpipe-360p-controls-overlay.txt` |
| GPU: the driver's ten read-back tests as Android processes | all pass | `ipad-runs/20261203-gpu/native-tests-bionic.txt` |
| GPU: 100 draws | 4.2 ms | `glspeed-bionic.txt` |
| GPU: one 1024x768 frame -- render / read back to the CPU | 3.4 ms / 13.0 ms | `readback-1.txt` |
| Shattered Pixel Dungeon title screen: SwiftShader / GPU, copy in the swap / GPU, copy in a thread (image 28) | 0.2 / 23 / 28-29 frames a second; 97% / 55% / 67% busy | `spd-title-screen.txt`, `spd-ab-presenter-thread.txt`, `spd-image28.txt` |
| the same game, in the dungeon (image 28) | 29.9 frames a second, the game's limit | `spd-ingame-presenter-thread.txt` |
| cold start / return of an application: NewPipe, Aurora Store, VLC, the game | 10.8 / 1.7 s, 6.6 / 1.0 s, 6.4 / 0.2 s, 2.2 / 1.2 s | `ipad-runs/20261203-perf/launch-times.txt` |
| cold start with the page cache emptied / with the files still cached: NewPipe, VLC, Settings | 11.1 / 2.4 s, 7.4 / 1.3 s, 2.2 / 0.9 s | `ipad-runs/20261203-perf/cold-start-io.txt` |
| the store over the USB cable: TCP, sequential block read, one 4 kB read | 7.2 MB/s, 7.1 MB/s, 2 ms | the same |
| VLC 3.7.2, local H.264 360p / 480p, drawn with GLES on the GPU | 16 / 14 frames a second | `ipad-runs/20261203-apps/vlc-h264.txt` |
| Subway Surfers 3.72.10 (Unity) on the GPU | loading screen drawn; 277 MB at 42% of loading, swap full at 93%, no menu | `ipad-runs/20261203-apps/subwaysurf-*` |
| zRAM (lz4) under that game | 289 MB of pages in 121 MB: 2.4 to 1 | the same |
| the GPU driver built twice from the same sources | byte-identical libraries | `mesa-android-build-11,13.log` |

## 6. Known issues and limits

**Security** (`ANDROID_DEVELOPMENT.md` 1.7 has the detail): Android 8.1 at
the December 2017 patch level, with a 2017 WebView; SELinux permissive;
a userdebug build with adb on the development link; no verified boot and
no encryption of `data.img`.  **Not a device for accounts that matter or
for untrusted content.**

**DRM and certification.**  The build has no Widevine and is not a
certified Android device.  Netflix and other services that require
Widevine or Play Integrity will not play, and nothing here tries to make
them.  Applications that require Google Play Services do not work: there
are none, by decision (no microG, no signature spoofing).

**Function:**

- Starts without a computer since 2026-12-03 (the system image is read
  from the iPad's flash), but **what Android writes then is kept in
  memory and lost at power-off**: nothing writes the flash
  (`STORAGE_ARCHITECTURE.md`).  Data persists only with the computer's
  store on the cable.
- After every iOS reboot the jailbreak has to be re-applied by hand.
- Video is decoded on the CPU: 480p is the practical ceiling, 360p the
  default (NewPipe: set once, see the log).
- OpenGL ES: 2.0 and 1.1 on the GPU, each frame copied once (13 ms for
  the full screen, in a thread beside the application).  No GLES 3, no Vulkan, no `SurfaceTexture`.
- Applications' ordinary windows are drawn by Skia on the CPU.
  `TextureView` and anything else that needs a hardware-accelerated
  window does not work.
- No suspend-to-RAM: Android's sleep turns the backlight off and stops
  drawing, the CPUs idle; asleep the tablet draws 410 mA against 466 mA
  awake and idle.  The Power key sleeps and wakes it (2026-12-04).
- No camera, Bluetooth, sensors or rotation in Android yet; recording
  sound is untested
  (the kernel has the drivers; the HALs are not written).
- A screenshot takes about 10 s (it is rendered by SwiftShader).
- 468 MB of RAM: one large application at a time, and none that needs
  300 MB of its own (Subway Surfers does not get past loading).
- **One unexplained reset** (2026-12-03): the tablet fell back to iOS
  about a minute into a large game's start, just after the zRAM device
  had been enlarged to 512 MB for a test.  No log survived; the boot
  script now keeps the kernel's log on the computer.
- A connection lost to the store's block devices is not waited out the
  way NFS was: Android has to be stopped and started.
- The store is read over the USB cable at 7 MB/s.  An application's first
  start after its files have left memory takes 7-11 s (2.4 s or less when
  they are still there).
- A large write to the store while a film plays (an installation, or
  F-Droid refreshing its repositories in the minutes after a start) costs
  the film a second or two of sound, in about two cases of three.
  Downloads over Wi-Fi, reads and CPU load do not.  Not solved: see the
  log of 2026-12-03.
- Android cannot move applications between its scheduling groups on this
  kernel (version 1 control groups without Android's permission rule):
  every application is scheduled as a foreground one.

## 7. Other iPads: a roadmap

The Android edition sits on the Linux port; a device needs that first.

| device | Linux port | what the Android edition would need |
|---|---|---|
| iPad 2 Wi-Fi (K93AP) | experimental, used here | -- |
| iPad mini 1 Wi-Fi (P105AP, A5) | the port's reference device: GPU, NAND volume beside iOS, PC-less boot, USB host | a device tree for 1024x768 (the same panel size) and its keys; it is the better target: its NAND route already gives local storage and a start without a computer.  **Untested: no such device here** |
| other A5 devices (iPad 2 GSM/CDMA, iPad 3, iPhone 4S, iPod touch 5) | not ported | the Linux port first; the 512 MB ones are as tight as this one, and the iPad 3's 2048x1536 panel is four times the pixels for a CPU composer |
| A10 / A12 / A13 devices (`devices/a10`, `a12`, `a13`) | separate ports, 64-bit | a different Android (9 or later, arm64), different GPU: not this edition |

## 8. Before publishing: a checklist

- [x] No credentials in the tracked files of the Android edition
      (searched 2026-12-03: keys, pass phrases, tokens -- the only ones
      are the emulator's test network, `SlateTest`, in `android/qemu`).
- [x] The computer's host name removed from the documents and scripts.
- [x] Tracked files searched again on 2026-12-03 for the owner's user
      name, home directory and e-mail address: none.
- [x] Paths contain no user name (`/mnt/development/...`); the ssh key is
      referred to as `~/.ssh/cascadia`.
- [x] **The git history carries the author's name and e-mail address in
      every commit**, as git does.  The published repository therefore has
      a history of its own, authored with GitHub's no-reply address
      (2026-12-04); this development repository is not pushed anywhere.
- [x] Screenshots under `/mnt/development/SlateAndroid/shots` and
      `ipad-runs` are outside the repository.  The four published with
      Alpha 0.1 were each looked at: no network name, no account, nothing
      of the owner's.  The rule stands for any added later.
- [x] `devices/`, `ui/` and the rest of the Linux edition in this branch
      were audited with the rest for the publication (2026-12-04): the
      owner's locality and a home-network address are replaced in the
      published copy; upstream's files are fetched, not republished.
- [x] A build from a clean clone (2026-12-04, from GitHub, on this
      machine): everything but Cascadia's firmware step; 1393 of the
      image's 1395 files the same bytes as the development build.
- [ ] The same on a second machine.
- [ ] A licence header or SPDX line on each of the edition's own source
      files (the HALs and scripts mostly have none yet).
