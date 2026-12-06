# Notices: licences, origins and what is deliberately absent

## 1. Slate OS's own work

Copyright (C) 2026 the Slate OS contributors.

Unless a file or the table below says otherwise, everything in this
repository is licensed under the **GNU General Public License, version 2**
([LICENSE](LICENSE)). Most of Slate OS's own source files do not carry a
licence header yet; this notice is what applies to them.

## 2. Project Cascadia (upstream)

Slate OS is a derivative of [Project Cascadia](https://github.com/rzxvx/Project-Cascadia)
(GPL-2.0, by rzxvx and contributors), at the commit named in
[`UPSTREAM`](UPSTREAM). Cascadia's history and its contributors' names are
in its own repository; this one starts from a single commit.

Three kinds of Cascadia material are involved:

**Fetched, not stored here.** `fetch-upstream.sh` brings the rest of
Cascadia into a clone. Those files are Cascadia's, under its licence.

**Copied unchanged**: `LICENSE`, `.gitignore`.

**Changed by Slate OS** (GPL-2.0, or the licence in the file; changed in
2026 for the iPad 2 and the Android edition):

- `devices/a5/cascadia`
- `devices/a5/initramfs/sbin/p105-stage2`
- `devices/a5/initramfs/usr/bin/wifi`
- `devices/a5/mesa/README.md`
- `devices/a5/mesa/files/src/gallium/drivers/sgx/sgx_device.c` (MIT)
- `devices/a5/patches/files/drivers/mmc/host/sdhci-apple-s5l.c`
- `devices/a5/scripts/add-dropbear.sh`
- `devices/a5/scripts/apply-kernel-patches.py`
- `devices/a5/scripts/assemble.py`
- `devices/a5/scripts/build-alpine-rootfs.sh`
- `devices/a5/tests/test-base-netconfig.py`
- `devices/a5/tools/ios-ssh.sh`
- `devices/a5/tools/p105-keys.c`
- `devices/a5/tools/sgx/mkpack.py`

Cascadia's `README.md` and `gallery/README.md` are replaced by Slate OS's
own; the other files under `devices/a5/` in this repository were added by
Slate OS.

## 3. Third-party material in this repository

| path | origin | licence |
|---|---|---|
| `devices/a5/patches/files/drivers/android/ashmem.c`, `ashmem.h` | the Linux kernel's Android shared-memory driver (Google) | GPL-2.0 |
| `devices/a5/patches/files/include/uapi/linux/ashmem.h` | the same | GPL-2.0 OR Apache-2.0 |
| `devices/a5/patches/tree/*.patch` | changes to the Linux kernel | GPL-2.0, as the kernel |
| `android/device/slate/k93/audio/audio_hw.c`, `media_codecs_slate_video.xml` and other device-tree files that carry its header | the Android Open Source Project | Apache-2.0 |
| `android/patches/**` | changes to AOSP 8.1 projects (ART, frameworks, libhardware, Launcher3, SwiftShader) | the licence of the file each patch changes: Apache-2.0 |
| `android/gpu/patches/*.patch`, `android/gpu/tests/slate-readback.c` | changes to, and a test for, Mesa | MIT, as Mesa |
| `ui/tests/data/*.json` | sample answers from the Open-Meteo API | data: CC BY 4.0 (Open-Meteo) |
| `gallery/ipad2-slate-os-v0.4/doom-freedoom.png` | a screenshot of doomgeneric with Freedoom | the game data: BSD-3-Clause (Freedoom) |
| `gallery/android-alpha-0.1/03-fdroid.png` | a screenshot of F-Droid | the application: GPL-3.0-or-later |
| `gallery/android-alpha-0.1/04-shattered-pixel-dungeon-gpu.png` | a screenshot of Shattered Pixel Dungeon (Evan Debenham) | the game: GPL-3.0 |
| the other Android screenshots | AOSP's own applications | Apache-2.0 |
| `gallery/android-alpha-0.2/01-launcher.png` | the Slate OS launcher's picture of its own screen on iOS | Slate OS's own |

## 4. Fetched when you build (not in this repository)

| component | licence |
|---|---|
| Android Open Source Project 8.1 | Apache-2.0 for most; other parts under their own, collected in the image as `/system/etc/NOTICE.html.gz` |
| Linux kernel | GPL-2.0 |
| Mesa, libdrm | MIT |
| SwiftShader (as in AOSP 8.1) | Apache-2.0 |
| Android NDK | per component (LLVM: Apache-2.0 with the LLVM exception) |
| Alpine Linux packages | per package |
| LVGL, with the Montserrat fonts it ships | MIT; SIL OFL 1.1 |
| Lucide icons | ISC |
| stb | MIT or public domain |
| Monocypher | BSD-2-Clause or CC0-1.0 |
| PocketSphinx | BSD-2-Clause |
| doomgeneric; Freedoom | GPL-2.0; BSD-3-Clause |

## 5. Deliberately not in this repository

- **Apple's firmware and software**: boot loaders, the kernel cache, device
  trees, Wi-Fi, Bluetooth and touch firmware, the GPU's firmware and the
  data computed from Apple's GPU driver. They are produced on the user's
  own computer from the user's own device's firmware.
- **Apple's SDK, headers and developer tools.** The iOS launcher
  (`android/ios/native-launcher/`, Alpha 0.2) is compiled against
  declarations written by hand from Apple's public documentation
  (`mini-uikit.h`) and linked by a linker written for it (`machlink.py`);
  its one binary in the repository, `prebuilt/SlateLauncher`, is built
  from that source and is Slate OS's own (GPL-2.0).
- **A jailbreak or an untether.** The test iPad's are their own authors'
  work, installed by its owner.
- **Keys for Apple's firmware.**
- **Images or dumps of any device's flash**, and files copied out of iOS.
- **Imagination Technologies' video-decoder firmware.** It is described in
  `VIDEO_ACCELERATION.md`; it is not included, was never loaded, and its
  licence forbids reverse engineering.
- **Device-specific data**: touch calibration, serial numbers, network
  names and keys.
- **The Slate OS wallpaper and logo artwork** (`ui/assets/`): their licence
  is not settled.
- **Android applications.** They are installed from their own sources
  (F-Droid, their publishers).
- **Credentials.** The Linux edition's assistant reads its API keys from a
  file on the user's computer (`ui/docs/AURA.md`).

## 6. Trademarks

Apple, iPad and iOS are trademarks of Apple Inc. Android and Google Play
are trademarks of Google LLC. PowerVR is a trademark of Imagination
Technologies. Other names belong to their owners. Slate OS is not
affiliated with or endorsed by any of them, is not a Google-certified
Android device, and contains none of Google's applications or services.
