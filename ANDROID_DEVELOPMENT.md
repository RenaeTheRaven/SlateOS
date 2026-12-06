# Slate OS — Android edition (experimental)

Android 8.1 (Go) for the iPad 2 Wi-Fi (K93AP), on Cascadia's own kernel and
boot chain.  This file is the handover: what was decided and why, what has
been verified on the iPad, what has not, and the exact next steps.

Branch `android-experimental`, worktree `/mnt/development/Project-Cascadia-android`.
The Linux edition (`main`, `/mnt/development/Project-Cascadia`) is not touched
by any of it: its sources, its build directory and its boot bundle are its own.

Companion documents: [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md),
[HARDWARE_SUPPORT.md](HARDWARE_SUPPORT.md),
[STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md),
[APP_COMPATIBILITY.md](APP_COMPATIBILITY.md),
[INSTALL.md](INSTALL.md) (installing Alpha 0.1),
[RECOVERY.md](RECOVERY.md) (the way back from every step),
[VIDEO_ACCELERATION.md](VIDEO_ACCELERATION.md) (the hardware video decoder: investigated, not driven),
[IOS_MODIFICATIONS.md](IOS_MODIFICATIONS.md) (what was changed on the owner's iPad).

**Status words used here.**  *Verified* = seen on the physical iPad, with the
date.  *Emulator* = seen under QEMU (`android/qemu/`), which says nothing
about the iPad's own drivers or speed.  *Built* = compiles / produced, not
yet run.  *Designed* =
written down only.

## 1. Architecture decisions

### 1.1 Android 8.1 (Go), not 9 or 10

| | 8.1 (API 27) | 9 (API 28) | 10 Go (API 29) |
|---|---|---|---|
| SurfaceFlinger without a GLES 2 driver | no: GLES 2 only, SwiftShader (a JIT rasteriser) composites every frame.  **This row said "yes, GLES 1.x / PixelFlinger" until 2026-12-03 and was wrong**: the 1.x render engine went with 8.0 (log, 2026-12-03) | no, same | no, same |
| External storage on a mainline kernel | **FUSE `sdcard` daemon** still in the tree | needs `sdcardfs` (not in mainline; a port to 6.12 is a project of its own) | same |
| RAM floor Google shipped it on | 512 MB (Go was introduced for this) | 512 MB, tighter | 1 GB in practice |
| Kernel pieces missing from mainline 6.12 | ashmem (ported here) | ashmem, sdcardfs | ashmem, sdcardfs |

The iPad has 468 MB usable and, today, no GLES 2 driver for Android (the
Linux edition's Mesa driver for the SGX543 is a later phase).  One of the
two reasons 8.1 was chosen -- composition without SwiftShader -- turned
out not to exist; the others stand (FUSE storage on a mainline kernel, the
512 MB Go profile), and 8.1 with SwiftShader is what runs in the emulator.
What SwiftShader costs on a 1 GHz Cortex-A9 is the open question the first
boot on the iPad answers.  This is a decision
from the sources, not from measurements of 9 and 10 on the iPad: neither
has been built.  API 27 still covers current F-Droid (minSdk 23) and Aurora
Store (minSdk 21) clients.

AOSP `android-8.1.0_r81`, product `slate_k93-userdebug`
(`android/device/slate/k93`), `go_defaults_512.mk`.

### 1.2 Android runs beside the boot's own Linux, not instead of it

The kernel boots Cascadia's initramfs exactly as the Linux edition does:
stage 1 (USB gadget, usb0 at 10.55.0.2), stage 2 (ssh, the digitizer's
firmware through `z2-boot`).  Then `slate-android` (`android/target/`)
mounts `/system` and `/data`, sets up zram and starts Android's `/init` as
PID 1 of its own PID and mount namespaces, chroot-ed into a tmpfs holding
Android's ramdisk.

Why: the digitizer needs `z2-boot` (userspace) before it produces events;
ssh into the outer Linux keeps working whatever Android does, which is the
only debugging channel there is (no UART on the bench, adb only once
Android is up); and Android's reboot inside a PID namespace cannot take the
machine down by accident.  Cost: a few MB for busybox and dropbear.

Not `pivot_root`: the boot's root is the initramfs (rootfs), which the
kernel refuses to pivot away from.  `chroot` into a tmpfs mount is enough.

The network namespace is shared: Android manages `wlan0` itself (Wi-Fi in
Settings, as on any tablet).  netd replaces the routing rules, so
`slate-android` puts the cable's subnet into the `local` routing table,
which is consulted before netd's rules and never flushed -- otherwise ssh
and the store would lose their route once Wi-Fi becomes the default
network.

### 1.3 SELinux permissive, with the real policy

Android 8.1's init, servicemanager and property service all abort without
SELinux; init refuses to start a service whose executable has no domain.
So the kernel has SELinux and Android loads its policy, permissive
(`androidboot.selinux=permissive`, a userdebug build).  Consequence for
storage: `/system` and `/data` must be filesystems that carry labels --
SquashFS and ext4 images on loop devices -- not bare NFS directories
(every file on NFS would have one label, and init would start nothing).

### 1.4 Graphics: no GL on the way to the screen

- **The screen is put together on the CPU, without GL**:
  `hwcomposer.k93` (`android/device/slate/k93/hwcomposer/`), an HWC 1.4
  that takes every 32-bit RGB layer as an overlay and copies or blends it
  (NEON) into a buffer, then onto `/dev/graphics/fb0` (the kernel's
  simplefb, 1024x768, B G R x).  SurfaceFlinger draws nothing itself.
  `frameworks/native` patch 0002 gives the composer what
  `gralloc.default`'s handle lacks (width, stride, format).  Scaled,
  rotated and plane-alpha layers go through a scalar path; a layer it
  cannot draw at all falls back to SurfaceFlinger's GL and is blended in
  at its place.
- **Video stays off GL too.**  `gralloc.default` allocates YV12
  (`hardware/libhardware` patch 0001), which is what the software
  decoders render into; the composer converts it to RGB and scales it to
  its place, a source row at a time (NEON; nearest neighbour; BT.601
  limited range whatever the stream says, since HWC 1 does not pass the
  colour space).  It does not clear under an opaque layer, and it does
  not read again a window that has not changed and was transparent over
  the part being redrawn (the player's window over the video).
- **Why** (the iPad, 2026-12-03): composition through SwiftShader cost
  9.5 s of CPU per frame of the home screen on the Cortex-A9; through the
  composer, 15-20 ms.  The emulator's figures for SwiftShader ("most of a
  core while anything animates") said nothing about the A9.
- SwiftShader (GLES 2 on the CPU) is still in the image: SurfaceFlinger
  will not start without a GLES 2 context, the fallback above uses it,
  and **screenshots are rendered with it** (`captureScreen`): 11 s of
  CPU each.  So `ro.slate.no_screenshots` (`frameworks/base` patch 0005)
  turns off task snapshots and the screenshot under a rotation; Recents
  shows cards without pictures.
- Vsync is the composer's thread and a clock, `ro.slate.hwc.fps`
  (default 30; `debug.slate.hwc.fps` to try another).  8.1's HWC1
  SurfaceFlinger never started its vsync model (`frameworks/native`
  patch 0003): without that patch every frame waits a second.
- Applications: Skia on the CPU.  `ro.slate.sw_render=true` makes
  `ThreadedRenderer.isAvailable()` false (`frameworks/base` patch 0001),
  as on the emulator without a GPU.  Measured on the iPad: about 16 ms
  for a frame of Settings' list.
- An application that asks for GL itself (games, video surfaces,
  browsers' own engines) loads SwiftShader: GLES 2, correct, and on this
  CPU **seconds per frame** -- such applications install and start but
  are not usable until there is a GPU driver (Phase 5).  `ro.slate.egl` /
  `ro.slate.app_egl` choose the driver for the system and for
  applications (`frameworks/native` patch 0001).
- Animations are off by default (overlay of SettingsProvider's defaults,
  `frameworks/base` patch 0004); the launcher is Launcher3Go without its
  search box, spring physics and generated icon shadows
  (`packages/apps/Launcher3` patch 0001); the wallpaper is a black square.
- `debug.slate.hwc=0` before SurfaceFlinger starts gives the old path
  back (framebuffer HAL + SwiftShader); `debug.slate.hwc.gles=1` keeps
  the composer and leaves every layer to GL.  `dumpsys SurfaceFlinger`
  prints the composer's frame counters.

The composer redraws only what changed when the layer list is the same as
the frame before (`surfaceDamage`; `frameworks/native` patch 0004 makes
windows drawn in software report the rectangle they locked).
`debug.slate.hwc.full=1` redraws everything.

Not built: a `captureScreen` that copies what the composer already holds.

**The GPU: for applications, not for the screen** (2026-12-03).  The
Android edition's kernel has the Linux edition's driver
(`CONFIG_DRM_APPLE_SGX`, `/dev/dri/renderD128`), and the port's Mesa
driver now builds for Android (`android/gpu`, bionic, API 27).  The
decision was what to connect it to.  Mesa's Android platform wants window
buffers it can import as dma-bufs; ours are `gralloc.default`'s ashmem,
which the CPU composer reads.  Replacing gralloc and the composer under a
system that plays video was the risk not taken: instead Mesa's EGL renders
a window into an image of the driver's own and copies it into the window's
buffer at `eglSwapBuffers`.  Gralloc, the composer and video are exactly as
they were; an application that asks for GL gets the GPU
(`ro.slate.app_egl=mesa`), and SwiftShader if the driver's data is not
mounted or `persist.slate.app_egl=swiftshader` says so.  The copy costs
13 ms a frame for the whole screen (the GPU's memory is write-combined:
slow to read); a game that took 5 s a frame took 45 ms.  Since image 28
a thread does the copy while the application draws its next frame: 35 ms,
28 frames a second (`debug.slate.egl.sync=1` puts it back in the swap).  The next steps,
in order of what they buy: a cached mapping of render targets in the
kernel driver (most of the 13 ms); gralloc buffers from the render node,
so that nothing is copied and the composer can show a full-screen game's
buffer as it is; `EGLImage`s from gralloc buffers.  Details:
`android/gpu/README.md`.

### 1.5 No AI, no AURA

By instruction: the Android edition carries no assistant, no speech
recognition or synthesis engine (PicoTts is left out of the product), no
Groq or ElevenLabs integration.  AURA stays in the Linux edition only.

### 1.6 Storage: images, wherever they live

`/system` = `system.sfs` (SquashFS, lz4hc), `/data` = `data.img` (ext4),
both from "the store".  Today the store is a directory on the computer,
on the USB cable: the two images as network block devices (NBD), the
plain files over NFS.  (Until 2026-12-03 the images were files over NFS
through loop devices; that loses writes when memory is short --
STORAGE_ARCHITECTURE.md 2.)  The requirement is that the
tablet works with the computer off; that needs local persistent storage,
which this iPad does not give Linux today.  See
[STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md) -- this is the largest
open problem.

### 1.7 Security: what this build is and is not

Stated plainly, because an application ecosystem invites real accounts:

- **Android 8.1, security patch level 2017-12-05** (what the build
  reports).  The platform, its media codecs and its WebView (Chromium 61)
  carry years of published vulnerabilities.  Treat web content and media
  from unknown sources as able to compromise the tablet.
- **SELinux is permissive** (1.3).  Android's second wall between
  applications and the system only logs.  The first wall -- separate Unix
  users per application, permissions, the INTERNET permission enforced by
  the kernel (patch 0009) -- is in force and was tested.
- **userdebug with adb over TCP 5555**, unauthenticated, root available
  (`adb root`).  On the cable that is the development link.  A firewall
  rule installed at boot (`slate-adb-fence.sh`) answers adb only on the
  loopback and the development link and drops it elsewhere, Wi-Fi
  included (emulator: dropped on an unlisted interface, answered on the
  listed one).  It does not survive a restart of netd.
- The outer Linux has a root ssh server (key only) on the same addresses.
- No verified boot, no encryption of `data.img` (it is a file on
  the computer: whoever reads that disk reads the tablet's data).  Private
  (adoptable) volumes are encrypted, with the key in `data.img`.
- Applications: only from F-Droid's signed repository or from Google Play
  through Aurora Store, both of which verify what they download; Android
  verifies each APK's signature at install.  Nothing was sideloaded from
  an APK mirror, nothing paid or DRM-protected was touched, no signature
  spoofing (so no microG) -- that would be a deliberate hole and is the
  owner's decision.
- Nothing in the image phones home: no Google services, no AI, no
  telemetry of this project's.

Consequence: fine as an experiment and for open-source applications with
no account behind them; **not** a device to type a banking password into.

### 1.8 Hardware video decoding: investigated, not built

**What the A5 has** (Apple's device tree for K93AP, iOS 8.4.1, and the
names in that kernel -- read on the computer, nothing run):

| block | device tree | iOS's driver |
|---|---|---|
| video decoder | `vxd`: `vxd,s5l8940x` / `vxd,s5l8920x`, 1 MB of registers, interrupt 50, clock 297, power gate 94, `vxd-version = 2`, `h264-playback-level = 41` (H.264 level 4.1: 1080p30) | `AppleVXD390` -- an Imagination PowerVR **VXD390**; H.264 and MPEG-4 (its error strings name both) |
| video encoder | `vxe,s5l8940x`, interrupt 48, power gate 96 | (an Imagination VXE) |
| scalers, JPEG | `scaler0/1`, `jpeg` (power gate 101) | `AppleJPEGDriver`, the M2 scaler |
| their IOMMU | `dart,s5l8940x` (`dart-nrt`), 4 KB pages, interrupt 117 | |

The port's kernel has a driver for none of these.  The camera's ISP, which
sits behind an IOMMU of the same family and runs Apple's firmware on its
own CPU, is the nearest thing it has (`apple-h4isp.c`), and shows the
shape: power gate and clocks through the PMGR driver, the DART, firmware
taken from the owner's own IPSW.

**What a decoder needs, bottom to top:**

1. *Power, clock, reset, IOMMU* for the block: known ground in this port.
2. *The firmware.*  A VXD is not a register-programmed decoder: it has an
   embedded processor that runs firmware and takes messages.  Apple's is
   inside the `AppleVXD390` kext in the kernelcache -- Apple's, so it
   would be extracted from the owner's IPSW like the GPU's microkernel
   and never distributed.
3. *The message protocol and the bitstream side.*  The same IP family
   (Imagination's "MSVDX": VXD370/375/385/390) was shipped by Intel in the
   Poulsbo and Medfield chipsets with open kernel and VA-API drivers
   (`psb_msvdx` in Intel's kernel trees, the `psb-video` VA driver).
   Those are the published description of how such a core is driven --
   *from memory, not checked against the sources in this session* -- but
   they drive Intel's firmware, and whether Apple's speaks the same
   messages is unknown until the kext is read.  That reading (as was done
   for the GPU and the ISP) is the bulk of the work.
4. *A kernel interface*: a V4L2 decoder (stateless if the firmware wants
   parsed slice headers, as the MSVDX drivers do).
5. *Android*: an OMX component for 8.1's `media.codec` on top of V4L2,
   listed in `media_codecs.xml` ahead of `OMX.google.h264.decoder`, which
   stays as the fallback; its output (NV12 or the like) as a layer the
   composer converts -- today's composer takes YV12, and the conversion is
   5 ms a frame.

**What it would buy.**  Software decoding is the limit of video here:
at 480p the decoder takes 0.72 s of CPU per second, at 720p60 the film
runs at 9 frames a second.  720p30 itself, the target, measured with a
local file (H.264 High, 2.5 Mbit/s): 15.9 of its 30 frames a second, the
decoder taking 1.31 s of CPU per second and the tablet 94% busy -- about
half of what is needed, with sound intact
(`ipad-runs/20261203-perf/h264-720p30-local.txt`).  The hardware is specified for 1080p30.  So
720p30 and above depend on this, and nothing else in the system does.

**Why it is not started.**  It is the GPU and ISP projects again in size
-- weeks of reverse engineering before a first decoded frame -- and
nothing short of a decoded frame can be verified.  The other priorities
of this phase each had something verifiable within reach.  Existing
public work on Apple's VXD specifically: none found in this tree's
research notes; not searched for on the network in this session.

## 2. Where things are

| | |
|---|---|
| AOSP source + out | `/mnt/development/SlateAndroid/aosp` (39 GB source; not in git) |
| ccache | `/mnt/development/SlateAndroid/ccache` |
| the store | `/mnt/development/SlateAndroid/store` (`system.sfs`, `ramdisk.img`, `data.img`) |
| build logs | `/mnt/development/SlateAndroid/*.log` |
| Linux-edition state backup taken before the first Android boot | `/mnt/development/SlateAndroid/private/linux-state-20261202.tar.gz` (holds Wi-Fi keys: mode 600, never commit) |
| device tree, patches, scripts, launcher | `android/` in this worktree |
| kernel fragment, ashmem | `devices/a5/config/android.config`, `devices/a5/patches/files/drivers/android/`, `patches/tree/0008-android-ashmem.patch` |
| kernel build tree (a copy, so the Linux edition's is untouched) | `devices/a5/build/linux` in this worktree |
| boot bundle | `devices/a5/output/` in this worktree |

## 3. Log

See the sections below; newest last.

### 2026-12-02

- Repository inspected; architecture chosen (above).
- AOSP 8.1 synced (shallow, 39 GB).  Build container `slate-android-build`
  (Ubuntu 18.04, OpenJDK 8 with TLS 1.0/1.1 re-enabled for Jack).
- Kernel: `config/android.config` + ashmem port.  **Built.**
- Store: unfs3 in docker on 10.55.0.1:12049.  **Verified** from the iPad
  (Linux edition's kernel) over the cable: 48 MB written at 5.4 MB/s, read
  back at 7.3 MB/s.
- `CASCADIA_EDITION=android ./cascadia k93 build`: bundle **built**
  (autostart off for the first boots).
- **First flash attempt did not happen.**  The iPad was running the Linux
  edition; I saved its state (`private/linux-state-20261202.tar.gz`) and
  rebooted it to iOS to kDFU the Android bundle.  iOS came back
  **un-jailbroken**: this iPad's jailbreak is Carbon, semi-untethered
  (`devices/a5/docs/k93-ios935-notes.md`), and someone has to tap
  "Jailbreak" in Carbon on the glass after every reboot.  ssh to iOS is
  refused until then, so nothing can be sent to the iPad from the computer.
  That reboot was my mistake (the note was there to be read first).  The
  iPad is in stock iOS, on charge, unchanged.  **Nothing of the Android
  edition has run on the iPad yet.**
- While the iPad waits: an emulated ARMv7 machine (`android/qemu/`), same
  Android image, same initramfs and launcher, kernel from the same source
  with the same `config/android.config`.  Everything seen there is marked
  *emulator* in these documents, never *verified*.
- `slate-android` takes block devices as well as image files
  (`STORE_KIND=none`, `SYSTEM_SRC`/`DATA_SRC`/`RAMDISK_SRC`).
- `android/apps/fdroid-fetch.py`: applications from F-Droid's repository,
  newest release that fits ARMv7 + API 27, each checked against the SHA-256
  in F-Droid's signed index (the index's certificate against F-Droid's
  published fingerprint).  20 fetched to `/mnt/development/SlateAndroid/apks`.
- `android/scripts/ios-probe.sh`: read-only questions to iOS about the
  flash (PPN or raw) and free space, for the storage decision.
- **AOSP 8.1 builds** (`slate_k93-userdebug`, `system.img` SquashFS 257 MB
  with fonts and codecs).  Two things stood in the way: Jack's TLS (above)
  and host ART on a 7.0 kernel (`android/patches/art/0001-*`,
  BUILD_INSTRUCTIONS.md).
- **Emulator: Android boots to the launcher.**  `sys.boot_completed=1`,
  Launcher3 on the 1024x768 framebuffer with status and navigation bars,
  drawn by Skia on the CPU and composited through the framebuffer HAL
  (by SwiftShader -- this entry said PixelFlinger; see 2026-12-03); adb over TCP works.  Screenshot:
  `/mnt/development/SlateAndroid/shots/emulator-01-first-launcher.png`.
  What it took, each of which the iPad would have hit as well:
  - `slate-android` could not find `chroot` under `env -i` with Android's
    PATH.
  - Nothing queued init's `nonencrypted` trigger (that is `mount_all`'s
    doing, and nothing is mounted by init here): zygote and all of class
    main never started.  `init.k93.rc` sets `ro.crypto.state=unsupported`
    and triggers it.
  - The product inherited `core_minimal` only: no libRS (zygote aborts
    preloading public libraries), no libcompiler_rt, no fonts, no key maps,
    no software codecs, no DefaultContainerService.  Now `core_base` plus
    what AOSP's generic tablet inherits beside its app list.
  - **A chroot is not enough for zygote.**  zygote unshares its mount
    namespace; descriptors it opened before that then lie outside its root,
    the kernel names them from the outer namespace's root
    (`/android/system/framework/...`), and zygote's descriptor whitelist
    refuses to fork system_server ("Unable to construct file descriptor
    table").  The launcher now moves Android's root onto `/` inside the
    namespace before the chroot (switch_root's method), so both names agree.
  - `config.disable_vrmanager=true` (set to save RAM) crashes SystemUI in
    8.1: the status bar registers with the VR manager unconditionally.
  - Emulator only: the generic ARM defconfig has suspend, and Android
    suspended the machine for good ten minutes after boot.  The emulator's
    kernel now has no suspend, like the iPad's.

### 2026-12-03

- **Emulator: a genuine third-party APK installs and runs.**  F-Droid 2.0.3
  (the current client, Jetpack Compose) from f-droid.org, `adb install`,
  launched, usable.
- **Emulator: the app store works end to end.**  Inside F-Droid, by touch
  input only: repository index fetched over HTTPS (5080 packages), an app
  page opened, Install, Android's own "install unknown apps" consent in
  Settings, the system installer's confirmation -- and
  `pm list packages -i` says `app.local1st.files installer=org.fdroid.fdroid`.
  The installed app opens from the store.  Screenshots
  `shots/emulator-02..05-*.png`.
- Emulated storage works: 8.1's FUSE `sdcard` daemon on the 6.12 kernel,
  `/sdcard` readable and writable.
- Android manages the emulator's Ethernet itself (EthernetService, netd's
  routing rules, DNS).  On the iPad the same stack will be given wlan0;
  that part is not exercised by the emulator.
- Two framework patches, both needed on the iPad as much as here:
  - `0002`: without xt_qtaguid, NetworkPolicyManagerService never releases
    its init latch; system_server stalls 30 s at every boot ("system isn't
    responding").
  - `0003`: **software rendering and hardware bitmaps.**  Image loaders
    (Coil, Glide) ask for `Bitmap.Config.HARDWARE` from API 26 on; a
    software canvas throws on one, and F-Droid crashed on its first app
    page.  With `ro.slate.sw_render` a request for a hardware bitmap now
    gets an ordinary ARGB_8888 one.  Without this patch the software path
    would crash most current apps.
- Emulator only: Android reports the network as metered (F-Droid asks
  before each download) because 8.1's EthernetNetworkFactory never adds
  `NOT_METERED`.  Wi-Fi does; nothing to fix for the iPad.
- Timings under emulation (TCG, not an A5): boot to `sys.boot_completed`
  ~127 s first boot, ~77 s second boot.  Not performance figures for the
  iPad.
- **Kernel patch 0009, Android's "paranoid network".**  8.1's userspace
  assumes the kernel refuses AF_INET sockets to processes outside group
  inet (3003) and lends CAP_NET_RAW / CAP_NET_ADMIN to groups 3004 / 3005.
  Mainline does neither: applications without the INTERNET permission had
  network, and wificond could not open its netlink socket.  Ported; tested
  both ways (`su` with and without the group).
- **Emulator: Android's Wi-Fi stack associates.**  On a simulated mainline
  radio (mac80211_hwsim; the access point is a second simulated radio run
  by the outer Linux, `android/qemu/wifi-ap.sh`): Settings > Wi-Fi by
  touch, scan lists "SlateTest", password typed on the on-screen keyboard,
  WPA2-PSK, DHCP lease, "Connected, no Internet" (the test network leads
  nowhere).  Android's HAL is the `bcmdhd` one talking nl80211 to a driver
  that is not Broadcom's -- the situation brcmfmac will be in.  The outer
  Linux keeps its own interface throughout (`NET=wifi`), as usb0 will be
  on the iPad.  `shots/emulator-06,08-*.png`.
- **Correction: SurfaceFlinger composes with SwiftShader**, and always
  did.  8.1's SurfaceFlinger demands GLES 2; PixelFlinger (GLES 1) makes
  it abort.  `ro.slate.egl` / `ro.slate.app_egl` (frameworks/native 0001)
  now say so explicitly.  This is the largest open performance risk on
  the real CPU: every composited frame is a software GLES 2 draw.
- Framework patch 0003 completed (thumbnails, activity transitions and
  Recents drew into hardware bitmaps and took system_server down);
  0004 + overlay: animations off by default, so there are few frames to
  compose.
- **Emulator: 24 applications, 24 install, 23 show a window, 0 crash**
  (APP_COMPATIBILITY.md): F-Droid, Aurora Store, NewPipe, VLC, Firefox
  (Fennec), Termux, Wikipedia, RetroArch, two GLES 2 games and others.
- **Emulator: Google Play through Aurora Store.**  Anonymous session, live
  charts; Facebook Lite, YouTube, Spotify and Subway Surfers downloaded
  from Play and installed (`installer=com.aurora.store`).  Facebook Lite
  and Spotify start to their log-in screens, Subway Surfers draws its
  loading screen, YouTube shows nothing without Google Play Services.
  `shots/emulator-09..16-*.png`.
- **The build declared no OpenGL ES** (`reqGlEsVersion=0x0`): Play
  therefore offered the device none of the above but Facebook Lite, and
  said "App not supported".  `ro.opengles.version=131072` (what
  SwiftShader provides) and Play offers Facebook, Messenger, TikTok,
  Spotify, YouTube, Subway Surfers, Plants vs. Zombies.  A one-line
  property was the difference between "almost nothing" and "most of the
  list".
- `adb shell monkey -p PKG 1` does not start applications on this build
  (not investigated); use `am start -n $(cmd package resolve-activity
  --brief -c android.intent.category.LAUNCHER PKG | tail -1)`.
- adb fenced to the development link by a firewall rule at boot (1.7).
- **Emulator: applications on a volume that can go away**
  (STORAGE_ARCHITECTURE.md section 7): the mechanism for cloud-stored
  applications works; needs dm-crypt and `loop.max_part` in the kernel,
  both added.
- **Emulator: cloud-stored applications, with the server pulled**
  (STORAGE_ARCHITECTURE.md section 8, `android/target/slate-cloud`): an
  encrypted application volume in an image on NFS; server stopped without
  warning -> Android stays up, only the application on that volume
  hangs; the watcher unmounts it and the application is hidden; server
  back -> mounted, application runs.  No crash, no ANR, filesystem clean.
- **Memory, emulator, first boot, idle 2.5 min** (MemTotal 442 MB):
  MemAvailable 132 MB; used PSS 298 MB + kernel 116 MB; zram holding
  98 MB in 38 MB.  Largest: SystemUI 107 MB, SurfaceFlinger 72 MB (its
  SwiftShader), system_server 38 MB, launcher 18 MB.  **The 250 MB idle
  target is not met.**  First cut found: AOSP's default wallpaper, drawn
  in software, costs SystemUI 76 MB (120 MB with it, 44 MB with a 64x64
  black one, same restart).  The overlay's default wallpaper is now that
  black square.  **After it, first boot, idle 2 min:** MemAvailable
  194 MB; used PSS 222 MB + kernel 98 MB; 40 MB swapped into 25 MB of
  zram; SurfaceFlinger 50, system_server 42, SystemUI 28, launcher 22,
  phone 12, keyboard 10 MB.  Userspace is under 250 MB; userspace plus
  kernel (320 MB) is not.  Still running and removable: phone, contacts,
  calendar, gallery, clock, their providers.  The largest single item
  left is SwiftShader inside SurfaceFlinger.

### 2026-12-03, the iPad

Everything below was measured on the physical iPad 2 (kDFU boot from RAM,
the store over the USB cable; NAND and iOS untouched).  Evidence:
`/mnt/development/SlateAndroid/ipad-runs/`, panel pictures
`shots/ipad-*.png`.

- **First boot.**  The Android-edition kernel boots; the store mounts;
  Android's init, SELinux policy, zygote start.  SurfaceFlinger died with
  SIGILL every 5 s inside SwiftShader's generated code: the Cortex-A9 has
  no integer divide instruction, SwiftShader's JIT (Subzero) was told it
  has.  The emulator is a Cortex-A15, which has one: **an emulator that
  is a better CPU than the device hides this class of bug.**
  `external/swiftshader` patch 0001 (asks the CPU; calls four C functions
  by address otherwise).
- **Second boot: `sys.boot_completed=1` after 3 minutes, then "System UI
  isn't responding".**  Looked at before changing anything:
  235 MB available; zram active (lz4, 320 MB, 35 MB swapped into 10 MB,
  swappiness 100); 1.6% iowait, the store reading 9.7 MB/s uncached; no
  dex2oat ran (first-boot package optimisation was not the cause).
  SurfaceFlinger at 117-172% CPU in every ANR report, 99.86% of its
  samples in SwiftShader's JIT code (`simpleperf`), **9.5 s of CPU per
  composed frame of the home screen** (0 when idle).  Everything that
  waits for a frame missed its deadline: SystemUI's service start,
  BackgroundDexOptService's bind, a broadcast to the clock.
- **`hwcomposer.k93`** (1.4): composition on the CPU without GL.  Boot to
  the launcher in about 40 s; **15-20 ms of SurfaceFlinger per frame**
  (compose 8-16 ms + copy to the panel 5-6 ms), 0 idle; no ANR.
- **Vsync never arrived** (`frameworks/native` patch 0003): after the
  composer, a fling in Settings still drew 1-6 frames.  The log had
  "Timed out waiting for hw vsync; faking it" 55 times: 8.1's HWC1
  SurfaceFlinger never starts DispSync's thread.  With it: 19-33 frames
  per fling, Settings 16-23 ms of its own CPU per frame, cold start of
  Settings 1.3 s (4.6 s before).  This was true in the emulator as well
  and nobody could have seen it there.
- **30 or 60 Hz** (`debug.slate.hwc.fps`), same flings: 60 Hz draws
  about a third more frames (30-36 against 23-33) at the same cost per
  frame (SurfaceFlinger 14-15 ms, Settings 14-18 ms), so about a third
  more CPU for the same gesture, with both cores near full.  30 is the
  default: steady, and it leaves a core's worth of time for the
  application.
- **Screenshots**: `screencap` took 10 s and 11.2 s of SurfaceFlinger's
  CPU (GL, whatever the composer is).  `ro.slate.no_screenshots`: Home
  from Settings 210 ms of SurfaceFlinger, Recents 300 ms; Recents shows
  the cards without pictures.
- **The launcher without decoration** (`packages/apps/Launcher3` patch
  0001): pulling up the list of applications cost the launcher 131 ms of
  Skia per frame with its full-screen gradient, 36 ms with a plain
  colour.  No search box, no spring physics, no generated icon shadows.
- Idle at the launcher: 1% CPU over 10 s (both cores), SurfaceFlinger 0.
- Android reads the battery gauge, wrote the backlight, opened the sound
  card, lists the touchscreen and the buttons (HARDWARE_SUPPORT.md).
  (At that hour: no finger on the screen yet, no Wi-Fi, no sound, no APK.)
- `store.sh images` after a failed build publishes the previous image
  without saying so (it happened twice today): check `build.sh`'s exit
  status before it.
- **The owner's test:** touch, the launcher and the interface work;
  Wi-Fi joined from Settings; "slightly sluggish but usable".  Then from
  here: Android's network is VALIDATED over `wlan0` (ping by address and
  by name); three notes played through Android's audio path, and the
  owner heard them.
- **A genuine APK on the iPad:** F-Droid 2.0.3, Fossify Music Player and
  Fossify Notes installed with `adb install` over the cable and started
  (`apptest.sh`, `TARGET=ipad`); F-Droid fetches its repositories over
  Wi-Fi (`shots/ipad-07-fdroid.png`).
- **"Launcher3 keeps stopping"** -- caused here, an hour earlier.  The
  log: the same `ClassNotFoundException:
  com.android.launcher3.graphics.FixedScaleDrawable` on the
  launcher-loader thread every time, the first one seconds after F-Droid
  was installed.  No low-memory kill in the event log, no frame with a GL
  layer, nothing from the composer.  The launcher patch had set
  `LEGACY_ICON_TREATMENT=false`; the flag is a compile-time constant, so
  the class's only use in code became dead, ProGuard removed it, and
  `adaptive_icon_drawable_wrapper.xml` -- inflated for every application
  that targets API 26 or later, whatever the flag -- still names it.  The
  preinstalled applications' icons were already in the launcher's cache,
  so nothing showed until an application was installed.  Fixed by
  leaving that flag as upstream has it and a ProGuard keep rule; checked
  by comparing every class named in the built APK's XML with the classes
  in its dex (58 named, 58 present), and by installing a third
  application with the launcher running (same pid afterwards, 0
  crashes).  **Changing a compile-time flag in a ProGuarded application
  needs that check; a launcher that starts proves nothing about the
  first application installed.**  The milestone saved before this
  (`ipad-usable-20261203`) has the bug; `ipad-apps-20261203` does not.
- **Partial redraws** (composer 1.5; `frameworks/native` patch 0004 and
  the damage part of 0002).  8.1 reports "everything changed" for every
  window drawn in software; the patch reports the rectangle the
  application locked (the rest of the buffer is copied from the previous
  one by `Surface::lock` itself), and SurfaceFlinger falls back to
  "everything" whenever a buffer is not the direct successor of the last
  one it latched.  The composer redraws the bounding box of the changed
  parts when the layer list is unchanged.  On the iPad: a blink of the
  text cursor or a typed letter is composed in 0.04-0.08 ms (15-20 ms
  before); over a session of Settings, search and typing 130 of 190
  frames were partial and the mean frame covered 63% of the screen.
  A scroll still changes the whole window.  **Checked against an
  independent rendering:** after those partial frames the framebuffer
  equals `screencap`'s picture (SurfaceFlinger's own GL composition of the
  same layers) pixel for pixel, on the search screen with the keyboard and
  on the list of applications (`ipad-runs/20261203-partial/`).
- **Video** (the composer's YV12 path, above).  Built-in player, local
  clips made with ffmpeg: H.264 360p and 480p and VP9 360p at 30 frames a
  second.  Colour bars on the panel against ffmpeg's own rendering of the
  same frame: 99.4% of the pixels within 2/255, the rest one column off at
  bar edges.  A paused full-screen frame under the player's dimmed
  controls against `screencap` (SurfaceFlinger's GL, which samples the
  YV12 itself): 99% within 4/255.
- **YouTube** in NewPipe 0.29.3 (F-Droid, checksum verified), Blender's
  Big Buck Bunny, over Wi-Fi.  The decoder is `OMX.google.h264.decoder`
  (and `OMX.google.aac.decoder`), read from the resource manager and the
  codec process's threads; NewPipe asks for MPEG-4 by default, so no VP9
  or AV1 is involved.  30 s windows, frames counted by the composer,
  underruns by AudioFlinger (`ipad-runs/20261203-video/`):

  | stream | where | frames/s shown | both cores busy | audio underruns |
  |---|---|---|---|---|
  | 240p | embedded (640x360) | 30.0 | 40% | 0 |
  | 360p | embedded | 29.9 | 52% | 0 |
  | 480p | embedded | 30.0 | 71% | 0 |
  | 360p | full screen (1024x576) | 29.9 | 61% | 0 |
  | 480p | full screen | 29.8 | 78% (87% before the two savings above) | 0 |
  | 720p60 (NewPipe's default) | embedded | about 9 | 94% | 4 s of gaps in 37 s |

  Per second of 480p full screen: decoder 0.72 s of CPU, SurfaceFlinger
  0.38 s (0.50 s before), NewPipe 0.31 s.  The decoder is the limit; the
  composer's share is 6.5 ms + 3.7 ms a frame.  Any translucent window
  over the video (the player's controls, Android's "Viewing full screen"
  notice) costs a blend of the whole picture per frame: 23 frames a
  second at 480p while the notice was up.
- **"No audio in video"** (the owner): the track was there and not
  silent in the HAL's own signal history; the music stream was at
  Android's default 5 of 15, -33 dB, against -11 dB for system sounds.
  Raised to 13: "audio is working".  `ro.config.media_vol_default=11` for
  a new /data.  The volume buttons are in the kernel's `gpio-keys` with a
  key layout; nobody has pressed one under Android yet.
- **The A5's hardware decoder**: Apple's device tree has `vxd`, `vxe`,
  `scaler0/1`, `jpeg` and `dart-nrt`; the port's kernel has a driver for
  none of them (`/dev/video0/1` are the cameras).  Not started.  The
  scaler would be the smaller piece, but colour conversion and scaling
  now cost 5 ms a frame on the CPU, so it would buy little; the decoder is
  where the time goes, and it needs iOS's driver reverse-engineered.
- Not measured: lip-sync as a number (frame rate and underruns are; the
  owner watched), rotated video, headphones, anything through a browser.

### 2026-12-03, the GPU

- **Mesa for Android.**  `android/gpu/build.sh`: NDK r27c, Mesa 26.1.8 at
  the Linux edition's pin with its driver, `-Dplatforms=android
  -Dplatform-sdk-version=27 -Dandroid-stub=true`, libdrm from Meson's wrap.
  Three things Android 8.1 needed (`android/gpu/patches`): no
  `atrace_init()` in its libcutils; **emulated TLS** -- before API 29 a
  thread-local variable is reached through `__emutls_get_address()`, each
  library links its own copy with its own storage, and libGLESv2 read a
  dispatch table that libgallium had never set there (every `gl` call a
  no-op, `GL_RENDERER (null)`).  Exporting the function from libgallium
  was not enough: an executable's own copy is found first.  Every
  reference in Mesa now goes through `--wrap` to one function that only
  libgallium defines.
- **Verified on the iPad, as Android processes** (`adb shell`): `glclear`,
  `gltri`, `glfs` (40 fragment shaders), `gltex`, `glblend`, `gldepth`,
  `glstencil`, `glcull`, `glvtx`, `glmip` -- every case right, each read
  back from the GPU.  `glspeed`: 100 draws in 4.2 ms.  `slate-readback`
  (1024x768): render 3.4 ms, read back 13.0 ms.
- **A real application.**  Shattered Pixel Dungeon (F-Droid, version code
  932, libGDX, GLES 2), title screen, 10 s windows:

  | GL | frames a second | application CPU per second | SurfaceFlinger | both cores busy |
  |---|---|---|---|---|
  | SwiftShader | 0.2 | 1.80 s | -- | 97% |
  | the GPU | 22.5, 23.1, 22.2, 21.8 (four runs) | 0.55 s | 0.31 s | 54-57% |

  The picture is the same (`ipad-runs/20261203-gpu/spd-*.png`); touch
  reaches the game (hero selection).  Not played further than that.
- **In the image** (build 26): the libraries in `/vendor/lib`, the pack
  bound at `/vendor/etc/sgx2d` from the store by `slate-android`, the
  loader's fallback.  Tried on the iPad: default (GPU), the pack hidden
  (SwiftShader, with a line in the log), `persist.slate.app_egl=
  swiftshader` (SwiftShader).  YouTube in NewPipe after it: 360p, 30.4
  frames a second, 54% busy, no underruns -- as before.
- **360p by default**: NewPipe opens a film at 720p60 unless told
  otherwise (3.8 frames a second here).  Settings > Video and audio >
  Default resolution > 360p, and the same for the pop-up player; 480p is
  two taps away in the player.  It is the application's setting, in
  /data: a new /data needs it again.
- Google Play through Aurora Store 4.8.4 on the iPad itself: an anonymous
  session works and Play offers YouTube 20.26.40.  Its installation
  stopped at "Failed to verify downloaded files"; not yet looked into.
- `android/scripts/ui.sh`: taps by what is written on the screen
  (uiautomator), for tests that go through an application's interface.

### 2026-12-03, lost writes, and the store on block devices

- **A data-integrity fault in the store, found and repaired.**  Aurora
  Store's "Failed to verify downloaded files" (YouTube, then Subway
  Surfers three times) was not Aurora's: its SHA check was right.  The
  images were files over NFS behind loop devices, and on a tablet short of
  memory that combination drops writes -- the NFS client does not wait for
  memory in the kernel worker threads the loop driver runs in.  28 write
  errors and one read error on `/system` in half an hour of a large
  download.  The whole account, the check of the damage (none left: the
  file system is consistent, every installed APK is intact) and the
  measurements are in STORAGE_ARCHITECTURE.md 2.
- The repair needed no new kernel: NBD was already in it.  `store.sh up`
  serves `system.sfs` and `data.img` with nbd-server next to unfs3;
  `slate-android` attaches them and mounts `/dev/nbd0`, `/dev/nbd1`.
  660 MB written and read back right with applications running; Android
  starts in 39 s.
- **What this says about earlier results:** nothing measured before
  depends on it (frame rates, the GPU tests), but any "an application
  crashed once" from the hours before could have been a page of `/system`
  that failed to read.  The one read error in the log was at uptime
  14717 s.
- Image build 27: the GPU's EGL with 5-6-5 configs (Plants vs. Zombies
  asked for exactly that).
- The backlight is Android's after all: the lights HAL was running and the
  earlier "the setting does not reach it" was a reading taken while the
  screen was dimmed.  Setting 102/255 gives 818/2047; Android's sleep
  gives 0 and the composer stops; wake restores both.  The events were
  injected over adb; the power key itself is still unpressed.
- A mistake of mine worth recording: a shell here-document inside another
  ended the outer one early and left a retry loop running on the
  computer for a minute.  Edits of that size go through a script file.
- **Subway Surfers** (3.72.10, from Play through Aurora, first attempt
  after the repair).  Unity 2022.3 on the GPU: the splash and the loading
  screen come up in full colour, in portrait (Android turns the display
  itself; the composer follows).  It does not reach its menu: memory.

  | minutes after start | loading bar | the game holds | system |
  |---|---|---|---|
  | 1.5 | 20% | 149 MB (PSS) | 167 MB available |
  | 3 | 42% | 277 MB (PSS) | 85 MB available; cached applications being killed |
  | 4.5 | 83% | -- | 7 MB of swap left |
  | 6 | 93% | 74 MB resident + 233 MB in zram | swap full; load 24 |
  | 7.5 | 93% | the same | no progress |

- **zRAM, from that measurement.**  With the game at its largest zram held
  289 MB of pages in 121 MB (2.4 to 1, lz4 -- the only algorithm in this
  kernel).  320 MB of swap is therefore 133 MB of RAM when full, a little
  over a quarter of the tablet.  A larger device was tried once, 512 MB:
  **the tablet reset about a minute into the game's next start** -- back
  in iOS, no log left, so whether the size had anything to do with it is
  not known (the first run, at 320 MB, sat with its swap full for minutes
  without falling over).  320 MB stays the default.  What the measurement
  does say: an application that needs 300 MB of its own does not fit in
  468 MB whatever the swap is called, and the ones that do fit (NewPipe 47
  MB, VLC 94 MB, a browser 86 MB, a small game 43 MB) leave the swap
  half empty.  The limit is the RAM, not the setting.
- **After the reset** (the iPad is in iOS again; starting Linux needs the
  owner: Carbon, Jailbreak, then `android/scripts/ipad-boot.sh`):
  - `data.img`: journal replayed by `e2fsck -fy` (free counts only), a
    copy from before kept in `store-backup/`.
  - The store's container: connection processes of nbd-server were left
    as zombies and the look-after loop took them for the server.  Now
    `--init`, a pid file, and it waits for the cable's address instead of
    failing to bind.  Tried on the loopback address: both exports, a
    refused write to `system`, a killed server back in 5 s.
  - `ipad-boot.sh` follows the kernel's log from the computer
    (`ipad-runs/kernel-follow-*.log`), so the next reset leaves its last
    lines behind.
  - The boot bundle was rebuilt (10:37) so that the next boot has today's
    launcher (the GPU pack, the block devices).  **It has not booted
    yet.**  The one that has is `store-backup/staging-bundle-20261203-
    0445.bin` and in the `ipad-gpu-20261203` milestone.
- **Not verified since the store changed** (the reset came first): YouTube
  in NewPipe on image 27 over NBD.  Nothing in that path changed except
  where the blocks come from, but it has not been seen.  First thing at
  the next boot, before a milestone is saved.
- The copy at `eglSwapBuffers` moved to a thread
  (`android/gpu/experimental`): written, draws correctly, not measured on
  a quiet tablet -- so not the default.  Both variants build to the same
  bytes every time (the default: the library in image 27, rebuilt twice).
- Hand-taken results on the iPad (three games) are in
  `android/apps/manual-results.tsv`, apart from apptest.sh's;
  APP_COMPATIBILITY.md has the Phase 2 list with each application's state and
  the Google Play Services / Widevine / certification limits.
- **The reset, looked for in the emulator** (the same kernel source, 468
  MB, image 27; `qemu-test/20261203-zram/`).  A process holding 330 MB of
  pages that compress like the game's: at 320 MB of zram the swap fills
  and everything stays up, as on the iPad the first time; at 512 MB the
  whole hog goes into swap (443 MB of pages in 196 MB of RAM); with a
  second hog the 512 MB fill and the kernel's OOM killer kills one, with
  no oops and Android still running.  **So a full 512 MB zram is not by
  itself what reset the iPad.**  What the emulator lacks is the iPad's
  drivers (GPU, Wi-Fi, USB).  One thing found on the way: Android's
  `init.rc` sets `panic_on_oops=1` and the kernel's command line has
  `panic=10`, so on the iPad *any* oops in any driver is a reboot into iOS
  ten seconds later -- which fits what was seen, and names no culprit.
  `ipad-boot.sh` now sets `panic_on_oops=0` for the sessions it starts
  (the image's default is left alone), so that the next one is logged and
  followed instead.
- **NBD under the same pressure**, emulator (its kernel rebuilt with NBD;
  `CONFIG_BLK_DEV_NBD=y` is now written in `config/android.config`, since
  the launcher depends on it): 300 MB written through `/dev/nbd1` while
  the two hogs exhausted memory and swap and the OOM killer fired; the
  file read back with the SHA-256 it was written with, no storage error
  in the kernel log.
- A mistake repeated, for the record: `pkill -f PATTERN` in a command
  line that contains PATTERN kills the shell running it.  It cost one
  emulator run that looked like a reboot and was not (caught before it was
  written down as one).

### 2026-12-03, the second boot: the store on block devices from the start

The owner started Carbon again after the reset; `android/scripts/ipad-boot.sh`
with the rebuilt bundle (the launcher with the block devices in it).

- **The rebuilt bundle boots.**  Android up 56 s after the kernel; the
  launcher's own line, "system and data: network block devices from
  10.55.0.1 12050"; `/android/system` on `/dev/nbd0`, `/android/data` on
  `/dev/nbd1`, the GPU pack still over NFS; zram 320 MB.  Wi-Fi rejoined
  its remembered network by itself.  The kernel's log is followed onto the
  computer (`ipad-runs/kernel-follow-*.log`) and `panic_on_oops` is 0 for
  the session: both new in the boot script, both seen working.
- **YouTube in NewPipe on image 27 over the block devices** (the check
  owed before a milestone): Big Buck Bunny, 360p embedded, 29.9 and 29.5
  frames a second in two 13 s windows, no underrun
  (`ipad-runs/20261203-storage/newpipe-360p-image27-nbd.txt`).  The owner,
  watching: "playback is good".
- **Loudness.**  The owner: "audio is very quiet on full volume".  The
  codec's master volume -- the Linux edition's volume control, which its
  key daemon moves and Android stops -- was at its boot value, 48 of 62,
  which is 14 dB below full, underneath Android's own volume.
  `slate-android` now sets it to 62 (0 dB, the top of iOS's own scale) at
  each start and logs it.  Set by hand while the film played; the owner:
  "audio is good".
- **Volume Up, the hardware key**: pressed by the owner.  12 edges on its
  GPIO line in `/proc/interrupts`, the key event delivered to NewPipe,
  the media volume at 15 of 15.  The first hardware key seen under
  Android.  The others have no edge counted yet.
- **Eight minutes of the same film, a 20 s window each minute**
  (`newpipe-360p-extended.txt`): 26.2-29.9 frames a second, the battery's
  thermistor from 30.2 to 30.9 C.  In the first three minutes, and once
  more later, the audio track underran (27,000-55,000 frames in a window:
  half a second and more of silence) and frames were short; in the other
  windows nothing was lost.  F-Droid was refreshing its repositories in
  the background for those first minutes (64% of a core, the network and
  `/data`).  **Not CPU time alone:** two busy loops beside the film,
  both cores at 99%, cost nothing -- 30.2 frames a second, no underrun
  (`background-load-cpuset-test.txt`).  What F-Droid's refresh takes from
  the player (the Wi-Fi link, `/data`, memory) is not separated yet.
- **Android's scheduling groups do not work here.**  `SchedPolicy:
  add_tid_to_cgroup failed to write ... (Permission denied)`: the
  mainline kernel lets only root, or the task's own user, move a task
  between version 1 control groups; Android's kernels add a rule that
  lets system_server (CAP_SYS_NICE) do it.  So every application stays
  in the `foreground` set whatever Android thinks of it.  Measured
  consequence for a film with a CPU-bound process behind it: none (above).
  Left as it is; the kernel rule is a few lines if it ever matters.
- **The emulator, the iPad's way** (`STORECONF=store-net.conf
  android/qemu/run.sh start`, a store server on the loopback address): NFS
  and both block devices through the launcher's own code, Android to
  `sys.boot_completed`, stopped, the devices detached, the image clean
  under `e2fsck`.  Two runs before that one died about 50 s in:
  `block nbd0: Receive control failed (result -103)`, then I/O errors on
  everything.  The cause is worth knowing: the store's link was `eth0`,
  Android's Ethernet service took it and cleared its address to configure
  it again, and Android's netd destroys every socket on an address that
  is removed.  **The link that carries the store must not be one Android
  manages.**  On the iPad it is `usb0`, which Android never has; in the
  emulator the link is now renamed first.  (Inferred from the timing and
  from the run with the link renamed, which has no error; netd was not
  traced doing it.)
- **The EGL presenter thread, measured on a quiet tablet**
  (`android/gpu/experimental`, the library bound over the image's;
  `ipad-runs/20261203-gpu/spd-ab-presenter-thread.txt`).  Shattered Pixel
  Dungeon's title screen, the same library, the copy in `eglSwapBuffers`
  / in the thread, twice each: 22.7, 23.1 / 28.1, 28.7 frames a second
  (the image's own library just before: 22.7 and 20.1).  The application
  uses more CPU doing it (0.73 s a second against 0.57), the tablet 65-69%
  busy against 53-58%.  In the dungeon itself: 29.9 frames a second, the
  game's own limit.  The picture is the same; touch moves the hero; the
  game left for the launcher and brought back twice keeps drawing; no EGL
  error, no crash.  VLC drawing H.264 with GLES is no different either way
  (13-17 frames a second at 480p in both: its decoder is the limit).
  Subway Surfers' loading screen draws.
- **Image 28: the thread is the default.**  The patch moved from
  `android/gpu/experimental` to `android/gpu/patches`; the driver built
  from the tree is the library that was measured, byte for byte (md5
  da3b898c...).  On the iPad, from the store, with nothing bound over it:
  Android up in 38 s; Shattered Pixel Dungeon's title screen at 28.3 and
  29.2 frames a second (`ipad-runs/20261203-gpu/spd-image28.txt`);
  **YouTube in NewPipe, 360p: 30.2 and 30.0 frames a second, no
  underrun** (`ipad-runs/20261203-storage/newpipe-360p-image28-nbd.txt`)
  -- video does not go through EGL and is as it was.  The launcher's
  volume line ran at this start ("sound: the codec's master volume at
  0 dB").  `/data` unmounted cleanly from its block device at the stop
  before (`e2fsck`: clean).
- **Milestones.**  `ipad-nbd-20261203`: image 27, the bundle that booted
  this session.  `ipad-gpu-thread-20261203`: image 28 with the same
  bundle.  The launcher inside that bundle is one line older than the
  tree (the master volume): after a boot from it, `amixer -c iPad2 cset
  name='Master Playback Volume' 62` on the tablet's Linux, or copy
  `android/target/slate-android` over.  The bundle rebuilt after this
  has the line and has not been booted.
- **Start times** (`ipad-runs/20261203-perf/launch-times.txt`; `am start
  -W`, the process killed first / in the background): NewPipe 10.8 s /
  1.7 s, F-Droid 10.5 / 5.7, Aurora Store 6.6 / 1.0, VLC 6.4 / 0.2, FOSS
  Browser 10.2 / 0.3, Shattered Pixel Dungeon 2.2 / 1.2.  Cold starts of
  6-11 s are the slowest thing a person meets here.
- **Where a cold start goes: the cable**
  (`ipad-runs/20261203-perf/cold-start-io.txt`).  NewPipe with the page
  cache emptied first: 11.1 s, 65 MB read from the store (54 MB of it from
  the system image), the two cores 42% waiting for I/O, 28% idle, 20% in
  the kernel, 11% in user code.  At once again, its files cached: 2.4 s,
  nothing read, 74% user code.  VLC 7.4 s / 1.3 s; Settings 2.2 s / 0.9 s.
  The cable: plain TCP 7.2 MB/s, a sequential block read 7.1 MB/s, one
  4 kB read 2 ms, the tablet 14% busy meanwhile -- the USB gadget link is
  the limit, not the block protocol and not the CPU.  Compiling
  applications further at install would not touch the 11 s; storage on
  the tablet would (STANDALONE_INSTALL_PROPOSAL.md).  The link's own speed
  belongs to the port's USB driver, shared with the Linux edition, and
  was not touched: it carries the running system.
- **Thirty minutes of YouTube at 360p** on image 28, nothing else done
  on the tablet (`ipad-runs/20261203-perf/newpipe-360p-30min.txt`; a 20 s
  window every two minutes, the film started again when it ended): every
  window inside the film at 29.8-30.2 frames a second, **no audio
  underrun in any**, 48-65% of the two cores, available memory steady at
  194-201 MB, swap steady, the battery's thermistor between 30.5 and
  30.9 C on the charger, no crash, no storage message in the kernel's
  log.  (One window caught the film's last seconds and counts 6 frames a
  second: the end, not a fault.)  Not established: hours rather than half
  an hour, on battery, with the screen's heat in a closed case.
- **The player's translucent controls over the film**
  (`newpipe-360p-controls-overlay.txt`): shown and hidden by a tap every
  two seconds for 18 s -- 29.8 frames a second with and without, no
  underrun; SurfaceFlinger's share goes from 0.15 to 0.22 s a second.
  The composer's saving for unchanged transparent layers holds.
- **720p30 in software, measured** (the Phase 2 target for the hardware
  decoder, taken here as the ceiling without it): 15.9 frames a second of
  30, both cores full.  Section 1.8 has the figure.  360p stays the
  default and 480p the selectable step up; nothing above is offered.
- **The official YouTube application on the iPad**: 20.26.40 from Google
  Play through Aurora Store, first attempt.  Its process starts (102 MB)
  and no window ever opens; its log repeats `GMS core API Availability.
  ConnectionResult=9`.  As in the emulator.  Left installed, stopped.
- **What does disturb a film: bulk data going up the cable**
  (`ipad-runs/20261203-perf/playback-disturbances.txt`,
  `playback-dirty-limits.txt`).  Beside the film at 360p: 40 MB downloaded
  over Wi-Fi -- nothing; the system image read with nothing cached --
  nothing; two busy loops -- nothing (earlier).  60-80 MB written to
  `/data` and synced: in 5 runs of 7 the film lost 1-2 s of sound (53,000
  to 101,000 frames) and showed 19-26 frames a second for the 20 s.  That
  is what F-Droid's refresh after a start, or an installation in the
  background, does.  Three things tried against it, none a cure: small
  dirty-page limits (8 MB / 2 MB: 4 runs of 8 still lose sound), a short
  request queue on the block device (16 requests of 256 kB, 4 for
  writeback: 4 of 4 lose sound), both set back.  And one thing learnt: 80
  MB sent up the cable by plain TCP, no filesystem at all, lost a second
  of sound in 1 run of 3 -- so part of it is the USB link under transmit
  load, which is the port's driver and was not opened.  Not pinned down
  further.  Until it is, or until the store is on the tablet: a film and
  a large installation at the same time will stutter.
- **Idle inventory** (`processes-idle.txt`): 202 MB in use by processes
  and 97 MB by the kernel of 476 MB, 269 MB free or reclaimable, 103 MB
  in zram stored in 34 MB.  The system pieces a tablet without telephone
  or camera could lose (phone, calendar and its provider, cameraserver,
  the statement service) come to about 12 MB together.  Not removed: too
  little to pay for the risk to applications that expect them.

### 2026-12-03, the third boot: "laggier than before", and image 29

The owner booted the rebuilt bundle (the one with the volume line): it
boots, the volume is right, **all the hardware buttons work** (the owner's
report; in the boot that could be inspected, edges were counted on Home
and Volume Up).  And: "NewPipe is noticeably laggier than before the
reboot."  Two causes, both found on the tablet
(`ipad-runs/20261203-perf/regression-after-reboot.txt`):

- **A live stream is not a film.**  The owner was watching a live
  channel.  NewPipe's "default resolution: 360p" applies to recorded
  videos; a live stream is adaptive (HLS) and the player takes the best
  rendition the device says it can decode and the network can carry --
  1280x720 here.  Measured: 25 frames a second of it at best, 9.5 at
  worst, the decoder alone using more than a core.  The device said it
  could: AOSP's list gives its software H.264 decoder 2048x2048.
  **Image 29 says what was measured instead**
  (`android/device/slate/k93/media_codecs_slate_video.xml`): H.264 to
  854x480 at 30 frames a second, VP9 to 640x360 at 30.  The same live
  stream on image 29: the player takes the 854x480 rendition, 29.7 frames
  a second, no underrun, 71-73% of the two cores.  Nothing is enforced --
  a 720p file or a rendition chosen by hand is still decoded as fast as it
  goes; players that ask are told the truth.
- **The official YouTube application, left installed by the test of the
  afternoon, starts with the tablet** and keeps trying to reach Google
  Play Services: 68 s of CPU in the first six minutes, 72 MB.  It cannot
  work here and was uninstalled (it is one tap in Aurora Store to have it
  back).  Lesson for the compatibility tests: an application that fails
  for want of Google's services is not left installed.
- Not a regression: image 28's presenter thread (video does not use EGL),
  the block devices (no error), the bundle (the same kernel).  A recorded
  film at 360p was not measured again in this boot before the change;
  after it, see below.
- Image 29 verified after the change: the live stream at 480p and 29.7
  frames a second; a recorded film at NewPipe's 360p at 30.0, no
  underrun.  Milestone `ipad-live480-20261203` (image 29, the bundle the
  owner booted).

### 2026-12-03, the flash: permission to look, and what is there

The owner: "prioritise standalone internal storage and independent boot
development.  The ultimate goal is to completely replace iOS with Slate
OS.  You have permission to investigate NAND and bootloader options, but
obtain my approval before destructive modifications."  Everything below
reads; nothing was written to the flash.

- **The flash is PPN.**  `nandctl readid` (already in the Linux edition's
  root): `50 50 4E` on both buses.  The question that had been waiting
  for iOS's `ioreg` was answered by the chips.  Geometry from their device
  parameters: 2 CAUs x 2048 blocks x 256 pages of 8 KiB a package, two
  packages; firmware `020076P`.
- **A reader for this geometry**, `android/nand/k93scan.c`, on the port's
  read-only `ppn.c` unchanged; it checks the device parameters before it
  reads anything.  The whole flash's page metadata in 13 minutes while
  Android ran, no bus failure.  (Built with the port's glibc
  cross-compiler: a static binary from the NDK would not start on the
  tablet's Linux, "TLS segment is underaligned".)
- **iOS 9.3.5's layout** worked out from those records, and **the map
  proved by reading through it**: LwVM's signature in logical block 0,
  the partition table (System 2041 MiB, Data 13,175 MiB), System's HFSX
  header with 124.9 MiB free.  `STORAGE_ARCHITECTURE.md` section 9.
- **Consequences**, written into `STANDALONE_INSTALL_PROPOSAL.md`: the
  NAND routes are open; System cannot hold Android's system image; the
  port's writer was proved on a different layout; and "replace iOS
  completely" meets the boot ROM -- iOS as a small boot loader that hands
  over by itself is what can be built.
- Not done: a block device and a mount of System from Linux; the
  kloader/"upgrade" iBEC test on 9.3.5 (needs the iPad in iOS on the
  cable); anything that writes.

### 2026-12-03, the flash, continued: System mounted under Linux

- **The whole System partition read through the map** and checked on the
  computer: the file count of the volume header, iOS 9.3.5's version
  file, and 130,272 pages of the shared library cache against the SHA-1
  hashes in Apple's signature -- none differs.
- **The map in 6.3 s instead of 13 minutes**, from the tables of contents
  at the end of each block group; equal to the full scan's in all
  1,097,042 logical blocks.
- **`k93nand`**: quick mount, LwVM, a read-only NBD device.  On the
  tablet, beside a running Android: `mount -t hfsplus -o ro /dev/nbd4
  /mnt/ios`; two large files hashed there equal the computer's copies;
  9.2 MB/s sequential, about 1.4 ms a scattered read (the cable: 7.1 MB/s,
  2 ms).  Stopped with TERM: clean.
- **A mistake of mine, and its repair.**  My first `k93nand` had a wrong
  check and fell into the slow path; `timeout` killed the ssh session, not
  the tool, and I then killed the tool in the middle of a page read.
  Both flash packages answered "general error" to everything after that.
  Repaired with the port's documented bring-up (reset, slow timing, power
  state, working timing) -- at the second attempt, because resetting the
  second package had put the first back into low power.  `k93recover`
  does both in the right order; 4096 pages re-read, identical to the
  morning's.  Nothing was written to the flash by any of it.  The tools
  now take signals only between pages, and `k93nand` refuses to build a
  map from packages in that state.
- **What follows for the plan:** Android's read-only system can be put on
  the flash by iOS and read by Linux, with no flash writer of ours at all
  (stage 2c-ro in the proposal).  It needs 165 MiB of room on System that
  only the owner can decide to make.

### 2026-12-03, the staged standalone installation begins

The owner approved three things: the removable boot files on iOS's System
once the start-from-iOS loader is verified; the removal of unneeded
keyboard dictionaries (backed up, recovery verified, iOS kept working); and
an investigation of the untethered jailbreak, to be installed only if it is
shown to be compatible.  Erasing iOS and raw NAND writes stay closed.
Every change to iOS is listed in `IOS_MODIFICATIONS.md`.

- **The launcher** (`android/target/slate-android`) has three new modes.
  `STORE_KIND=auto` (the default now): if a computer is on the cable and its
  store answers, everything is as before; otherwise the store is the
  tablet's own flash.  `STORE_KIND=flash`: `k93nand` serves iOS's System
  partition read-only on `/dev/nbd4`, it is mounted as HFS+ read-only, and
  `/slate` in it is the store.  `DATA_KIND=ram`: `/data` is a tmpfs laid
  over a read-only SquashFS seed (or empty without one); what Android
  writes is gone at the next start.  That is the price of having no flash
  writer: the owner has not approved raw writes, and none is ready.
- **A reset, and what it showed.**  While a long read of the flash ran
  (`k93scan raw`, the baseline dump), Android was started beside it.  Ten
  seconds after `boot_completed` the tablet reset into iOS.  The reader's
  only message was `timeout: FMI+0x1c = 0x0000008c` -- and the bits it had
  been waiting for (0x18) are set in the very value it printed: the flash
  had answered; the process had been off the CPU for more than the 100 ms
  the wait allows.  The reader then did what the port's code does after a
  failure, `ppn_recover()`: a reset of the flash controller through the
  power manager.  It had never run on this iPad before.  Seconds later the
  tablet was gone.  *That the reset caused it is not proven* (no kernel
  message got out); the sequence is all there is.  Both halves are fixed in
  `android/nand`: waits do not count time the process was not polling
  (`k93late.h`), and a failed read is read again, three times, with no
  controller reset.  **Not yet verified under load on the iPad.**  It
  matters: the standalone store is exactly a flash reader under Android's
  load.  The owner's real `data.img` was not attached (Android was running
  on a copy), and the dump stopped at 613,984 of 1,921,137 pages: to be
  repeated with Android stopped.
- **The store a tablet carries** (`android/scripts/standalone.sh pack`):
  `system.sfs` recompressed with zstd -19 (247 -> 192 MiB), compared with
  the original file by file, labels and owners included; ramdisk; GPU data;
  202 MiB in all.
- **iOS, read-only** (`android/scripts/ios-standalone.sh probe`): 104 MiB
  free on System; no `du`, `wc`, `tr`, `awk`, `nohup` on this iOS, so iOS
  lists and the computer counts.  The dictionaries are stored
  **HFS-compressed**: 392 MiB of content in about 240 MiB of disk.  Removing
  them frees the 240; a restore from the backup writes them uncompressed.
  Any language can be put back; all 53 at once would be about 48 MiB short
  even with Slate's files removed.  The owner was told before the removal.
- **The loader is verified on this iOS** (the port's `--stay` test): kloader
  and the patched iBEC, both in `/var/tmp`, no file on System.  The iPad
  appeared in Recovery (CPID 8940, BDID 4) and one `reboot` returned it to
  iOS.  It took 787 s because kloader hands over on the wake from sleep:
  the screen is dark and the iPad is off USB until Home is pressed.
- **The boot bundle** was rebuilt with the new launcher, `k93nand` and
  `k93recover` (a2a1704f...; the last booted one, d301442f..., is in
  `store-backup/`).  Unverified until it boots on the iPad.
- **The untether, so far static only.**  EverPwnage 2.0 (March 2026) added
  the iocaste untether for 9.3.5/9.3.6; its README says "Only 32bit devices
  are supported", and the binary in the port's cached EverPwnage 2.0.3
  carries a device table that names `iPad2,1`.  It installs through racoon,
  `/etc/dhcpd.conf`, `/etc/fstab` and a replaced `wifiFirmwareLoader`, and
  says it undoes its changes if installation fails.  No uninstall or
  recovery procedure is documented upstream.  Not installed.

### 2026-12-03, Android from the tablet's own flash

- **Started from iOS, no kDFU**: `linux` on iOS (kloader, 12H321's patched
  iBEC) loaded `/kernelcache` from iOS 9.3.5's System partition and Linux
  came up; the rebuilt bundle (a2a1704f...) started Android on the cable
  store as before.  So that iBEC reads this iOS's flash layer, LwVM and
  HFS+ -- the open question of `p105-nand-other-ios.md` for the boot.
- **Android from the flash** (`STORE_KIND=flash`, cable attached only to
  watch): `k93nand` mapped the flash in 6.1 s, System mounted read-only,
  `system.sfs` (zstd) loop-mounted from it, the GPU data bound from it,
  `/data` a tmpfs.  `boot_completed` **95 s** after `slate-android start`
  on an empty `/data`; **63 s** with the 27 MiB seed (Wi-Fi settings,
  NewPipe, the browser) as the read-only lower layer of an overlay (seed
  read over the cable for this test; system from the flash).  60 MiB read
  from the flash at 8.9 MB/s while Wi-Fi scanned: no error on either.
- **The first attempt took ten minutes** and Android reported "System UI
  isn't responding": at that start the Wi-Fi chip stopped answering
  (`sdhci-apple-s5l: data buffer could not be realigned`, then
  `brcmf_sdio_htclk: HT Avail request error: -5` 100,000 times, each
  printed to the serial console).  Unbinding and binding the SDIO host
  brought the chip back.  It did not happen at the next two starts, and
  neither the flash reader's start nor its reads reproduce it.  Open.
- **A reset, with its cause on record this time.**  Seconds after Wi-Fi
  connected on the seed, the kernel died in
  `brcmf_p2p_send_action_frame+0x26c` (`wpa_supplicant`, NULL + 0x1214):
  the driver sends every action frame through a P2P device interface that
  nothing here creates; on a social channel the first use is the
  `saved_ie.probe_req_ie_len` test.  `panic=10`, back to iOS.  This is
  independent of the store, depends on what the neighbourhood transmits,
  and may be what was behind the "unexplained" reset of the morning and
  the one of 20:18 (no log survived either; the flash reader's
  `ppn_recover()` stays a suspect for the latter and stays removed).
  Patch `devices/a5/patches/tree/0010`: the primary interface when there
  is no P2P device.  Bundle dfc579ca...: **built, not yet booted.**

### 2026-12-03, the first start with no computer, and the data that was deleted

- **Android started with the cable out** (the owner: `linux` run over ssh,
  cable pulled while the screen was dark, Home pressed).  The tablet's own
  log: `UDC state=not attached`, `store: no computer on the cable`,
  `store: the tablet's own flash (System:/slate)`, `/data` in memory over
  `/mnt/store/data-seed.sfs`; Android's init 14 s after the kernel.  The
  kernel was the one with the Wi-Fi driver fix; no oops, no SDIO error.
- **The owner saw `com.android.phone` and Clock stop.**  Logs taken before
  anything was touched (`ipad-runs/20261203-standalone/nocable-*`):
  SQLite could not open databases under `/data/user_de/0/...` with ENOENT,
  because the directories were gone: 142 whiteouts in the overlay's upper
  layer.  The package manager had deleted them itself.  For 53 packages
  `installd` answered `Failed to restorecon ... (code 95)`, the package
  manager "recovered" by destroying the package's data and creating it
  again, and that failed the same way 193 times.  Code 95 is EOPNOTSUPP:
  Android 8.1's policy has no `fs_use` rule for `overlay`, so the kernel
  does not treat the overlay as a filesystem that stores labels (its mount
  line lacks `seclabel`; the squashfs under it and the tmpfs over it have
  it) and refuses `setxattr security.selinux`.
- **This also happened in the cable test of the seed earlier the same
  evening**, which was reported as "63 s over the seed" from
  `boot_completed` alone.  That report was wrong to stop there: an
  Android that deletes its applications' data has not started correctly.
- **Fix:** `fs_use_xattr overlay u:object_r:labeledfs:s0;` in the
  platform part of the policy (`device/slate/k93/sepolicy-plat/fs_use`,
  `BOARD_PLAT_PRIVATE_SEPOLICY_DIR`; the vendor part cannot carry the
  statement on 8.1 -- the first build failed there).  The policy is in the
  ramdisk.  Tested on the iPad with the new ramdisk read over the cable
  and everything else from the flash: mount line with `seclabel`; 0
  restorecon failures, 0 "Recovery failed", 0 fatal exceptions, 0
  whiteouts; `/data/user_de/0/com.android.deskclock/databases` labelled
  `app_data_file`; Wi-Fi connected, 2 of 2 pings; NewPipe opened with the
  owner's tabs.  A superblock keeps the labelling behaviour it got when it
  was mounted, so this showed only at the second start after the new
  policy was loaded; **a cold start with the new ramdisk on the flash is
  still to be seen.**
- The system image built with it (image 30) is not deployed: the flash and
  the cable store keep image 29's system; only the ramdisk changes.
- **Cold start with the new ramdisk on the flash** (21:53, cable in, the
  computer's store stopped on purpose): `store: a cable, but no store on
  the computer after 20 s`, then the flash.  The overlay's mount line has
  `seclabel` from the first mount; 0 restorecon failures, 0 "Recovery
  failed", 0 fatal exceptions, 0 whiteouts; NewPipe and the browser
  installed; Wi-Fi connected, 2 of 2 pings; the screen enabled 69 s after
  the kernel started, 20 of them the wait for the computer.  No oops, no
  SDIO error, no read error on `/dev/nbd4`.  Milestone
  `ipad-standalone-20261203`.

### 2026-12-03, night: the full image of the flash

- **Every page read** (`k93scan raw`, 21:57-22:48, Android stopped, the
  tools with the scheduling-proof waits and without the controller reset):
  2,097,152 pages, 17.2 GB on the computer, 0 bus failures, 0 general
  errors.  1,801,403 written, 286,021 erased, 9,728 in 38 retired blocks.
- **Verified four ways** (`android/nand/k93image.py`, results in
  `ipad-runs/20261203-nandfull/verify-*.txt`): 40,000 written pages read a
  second time are identical; all 1752 tables of contents agree with
  1,792,296 page records; the System partition rebuilt from the image
  mounts on the computer and the 14 files of `/slate`, the kernel, the
  ramdisk, the device tree, kloader and the iBEC have the hashes they were
  installed with; 509 MiB of Apple's library cache match the page hashes in
  Apple's own signature.
- **It cannot be put back**: nothing here writes the flash, and Data's
  file contents are encrypted with keys that exist only in the iPad.  It is
  the record of the state before any writer of ours exists.
- The map built from the image has 1,074,976 logical blocks, the number
  the launcher's reader reports at every start.

### 2026-12-03, night: the hand-over daemon on the iPad

Installed with the owner's word (`ios-standalone.sh handover-install`).
Evidence in `ipad-runs/20261203-standalone/handover*`.

- **Guards, under launchd without handing over** (`handover-test`): the
  stay-in-iOS switch, no second hand-over within ten minutes, the switch
  set during the 25 s wait, one loader per start of iOS: 4 of 4.  The
  ten-minute guard also held three times in the real situation, after
  failed hand-overs ("handed over 276 s ago and iOS is back").
- **Attempt 1 (22:56, fired by hand): nothing happened.**  iOS killed
  kloader one second in: `per-process-limit` in its memory report.  A
  launch daemon's own process is allowed 5 MB
  (`com.apple.jetsamproperties.K93.plist`, Daemon/Override/Global);
  kloader holds 5.5 MB.  Reproduced with a 12 MB stand-in: killed as the
  job's process, alive as its child and as an orphan.  Fix: kloader as a
  child, `AbandonProcessGroup` in the plist.  iOS had not restarted.
- **Attempt 2 (23:04, same session): iOS panicked and restarted by
  itself**, in kloader, reading 0x200 bytes 2 MB below where the kernel
  was -- its search for the kernel went wrong in a session where a loader
  had been killed half-way and Carbon had been run twice.  Fix: one loader
  per start of iOS.
- **Attempt 3 (23:10, fresh session, fired by hand 100 s after the
  jailbreak): Slate OS started.**
- **Attempt 4 (23:23, started by Carbon's jailbreak itself, 28 s after
  it, 2.3 min after iOS's start): the tablet slept and the wake hung**;
  Power + Home brought iOS back.  Measured in the next session: load
  average about 10 for the first minutes (iOS still starting; Carbon
  restarts the screen's processes), under 3 some minutes later, under 1 at
  rest.  Fix: wait 25 s, then until the load has been under 3.0 twice
  running; give up after 8 minutes.
- **Attempt 5 (23:40 jailbreak, nothing from the computer): the daemon
  started the loader 3.3 minutes after the jailbreak, the owner pressed
  Home at 23:52, Slate OS answered at 23:52:18** and Android started.
- So: one hand-over of the intended kind has worked.  The load explanation
  rests on few runs; "reliable" needs several clean ones in a row, and the
  moment to press Home is not visible on the tablet.
- Wi-Fi during these runs: the driver was asked five times at each start
  for an action frame outside a P2P session (the 2026-12-03 crash) and
  answered `sending action frame has failed`; a 25 s Wi-Fi Direct search
  did no harm.  An eight-hour soak (`wifi-soak.sh run 480 --stress`)
  started at 23:53.

### 2026-12-04, morning: the night on Wi-Fi

`wifi-soak.sh run 480 --stress`, from 23:53:10 to 07:07:09 (435 samples,
7 h 14 min; stopped 46 minutes early by hand, to use the owner's morning
for hand-over cycles).  Android idle on the cable, the computer's store,
nobody using the tablet.  **Verified on the iPad:**

- The tablet answered every minute: 0 samples "gone", 0 restarts, uptime
  26,091 s at the end.  Android: 0 fatal exceptions, 0 ANRs, 0 low-memory
  kills; four cached processes ended, as they do.  230 MB available and
  14 of 320 MB of swap in use at the end.
- Connected in 420 of 435 samples.  The other 15 are the first one (51 s
  after the start) and the 14 taken about ten seconds after a Wi-Fi
  off/on: all 14 were connected again at the next sample.  How long a
  reconnect takes was not measured more finely than that minute.
- Pings to 1.1.1.1 through `wlan0`: 2101 of 2175; outside those 15
  samples, 2099 of 2100.  6 ms on average; two minutes were slow (137 ms
  at 06:16, 115 ms at 06:24).  Signal -38 to -35 dBm (the tablet was a
  few metres from the access point: nothing here says anything about
  range).
- The kernel, from the whole night's log
  (`ipad-runs/kernel-follow-20261203-235228.log`), not from the CSV:
  **0 oopses, BUGs or warnings.**  The frame that crashed the driver on
  2026-12-03 was asked for 20 times, in four bursts of five (02:53, 02:54,
  05:18, 07:01), and refused each time (`sending action frame has
  failed`).  Only the first burst follows a stress step; Android sends
  them by itself too.  The 29 Wi-Fi Direct searches caused none.
  `could not get assoc req (-52)` once per association (15), harmless.
  The SDIO host logged one line, 3 s after the start (a data word late,
  realigned), and nothing in the seven hours after.
- A flaw in the soak's own numbers: its kernel counters are counted in
  `dmesg`, whose ring wraps during a night, so they fall as well as rise
  (brcmfmac 3 -> 0 -> 10 -> 5 -> 10).  The kernel follower's file is the
  record; the CSV's connection, ping and Android columns are not affected.
- **Not covered:** Wi-Fi under load (video, downloads) for hours; the
  same from flash with no cable; a weak signal; the intermittent SDIO
  failure at start, which did not show.

Also new: `ios-standalone.sh handover-watch` and `linux-wait`.  They only
look at the cable (`lsusb`, then ssh to Slate OS) and say when the tablet
leaves USB under the loader -- the moment to press Home, which the dark
screen does not show -- with a desktop notification on the computer.
Nothing is sent to iOS: a login there raises the load the daemon waits on.

### 2026-12-04, morning: the hand-over, twice more

Same daemon as attempt 5, nothing changed on the iPad.  Each cycle: Slate
OS's `reboot` to iOS, the owner taps Jailbreak in Carbon and leaves the
tablet alone, `handover-watch` reports the USB disconnect, the owner
presses Home, `linux-wait` reports Slate OS and Android.  Nothing was sent
to iOS from the computer.  **Verified on the iPad:**

| cycle | iOS on the cable | left USB (loader) | Slate OS answers | Android booted |
|---|---|---|---|---|
| 6 | 07:08:38 | 07:18:08 | 07:18:35 | 07:19:22 |
| 7 | 07:30:29 | 07:34:12 | 07:34:40 | 07:35:23 |

- After each: 0 kernel oopses, 0 fatal exceptions, 0 "Recovery failed",
  Wi-Fi connected by itself, the computer's store on the cable.
- Cycle 7's loader ran 3 min 43 s after iOS appeared on the cable --
  about where attempt 4 hung without the wait for iOS to settle.
- With attempt 5 that is **three hand-overs in a row started by the
  jailbreak alone**, none failed since the settle wait went in.
- The ten-minute guard was respected, not tested, here: cycle 7's restart
  was held back until 07:30.
- **Not covered yet:** the same with the cable unplugged (Android from the
  flash store; no watcher, so the owner waits about five minutes and
  presses Home).  The daemon's own log of these cycles (how long it
  waited) is on iOS and has not been read: a login to iOS disturbs the
  very thing it measures.

### 2026-12-04, 08:15: the hand-over with no cable, and a fourth on it

- **Cycle 8 (08:02, on the cable):** iOS had sat idle for a quarter of an
  hour before the jailbreak, so the daemon's wait was short: the loader
  ran about 40 s after the tap.  Slate OS answered 08:03:20, Android
  booted 08:04:06.  The owner had no instructions in front of them at the
  time ("im not actually sure what im doing"): the steps are now given in
  full, in order, each time.
- **Cycle 9 (the disconnected one).**  08:15:03 `reboot` to iOS; 08:16:35
  the owner unplugged the cable, tapped Jailbreak, left the tablet alone,
  pressed Home after about five minutes; 08:31:05 the cable was plugged
  back in and Slate OS answered, 361 s into its uptime.  **Verified on
  the iPad**, from its own kernel log
  (`ipad-runs/20261204-nocable/`):

  | uptime | |
  |---|---|
  | 5.9 s | USB: not attached |
  | 6.2 s | `store: no computer on the cable` |
  | 12.7 s | the flash map: 1813 block groups by their tables, 7 page by page |
  | 12.8 s | `store: the tablet's own flash (System:/slate)` |
  | 14.3 s | `/data` in memory over the seed |
  | 361 s | USB: the computer appears (the cable, plugged in by the owner) |

  At 375 s: Android booted, 53 packages, Wi-Fi connected by itself (the
  seed's network), 0 kernel oopses, 0 fatal exceptions, 0 "Recovery
  failed", 14 of 256 MB of the in-memory `/data` used, battery 98%.  The
  driver refused the crashing action frame five times, as at every start.
- **So the whole chain has now run with no computer anywhere in it:**
  iOS -> the owner's Jailbreak tap -> the daemon's wait -> the loader ->
  the owner's Home press -> Slate OS from the flash -> Android.  Five
  hand-overs in a row since the settle wait went in (23:43, 07:18, 07:34,
  08:02, 08:2x), none failed.
- What it still asks of the owner: the tap in Carbon (the jailbreak is
  semi-untethered; the untether is not installed, by the owner's order)
  and the Home press, with no sign on the screen of when.  What it still
  cannot do: keep anything Android writes (section 10 of
  STORAGE_ARCHITECTURE.md).

### 2026-12-04, morning: storage -- the owner's terms, and a power-cut rig

- Offline look at the flash image (STORAGE_ARCHITECTURE.md section 10),
  then the owner's terms: no hardware keys, no decryption of iOS's data,
  no protected Apple firmware; iOS's file-system interfaces, container
  files, simulated flash, synthetic data.  Two of my steps toward the
  first three had already been stopped by a safety filter; they are not
  retried.
- **The limit, written down (section 11.1):** iOS's file system exists
  only while iOS runs; Slate OS replaces iOS while it runs; so there is no
  interface through which Android's writes could reach the tablet's flash
  without a flash write of ours.  Standalone internal storage is therefore
  blocked, not delayed.
- **What was built instead (emulator, synthetic data):**
  `android/storage/` -- a logged data disk (`run.sh DATALOG=1`), a
  checker that replays the log to any moment as a power cut would leave
  the disk (`cutlog.py`), a synthetic workload with a manifest of
  promises, Android's own run through a first start and two installs, and
  six boots on cut disks.  1,782 cuts with the launcher's mount options:
  none left a wrong disk.  Two controls (no write barriers; no fsync)
  fail as they should.
- **The launcher** now runs `e2fsck -p` before it mounts `/data` and
  starts in memory, saying so, when that fails.  *Emulator*; not in the
  tablet's bundle.
- Android's writes, measured: 43 MiB for a first start, 0.1 MiB a minute
  idle, about twice an APK's size and more to install it.

### 2026-12-04, late morning: toward Alpha 0.1 -- memory, recovery, the Wi-Fi bus, video

The owner's list: the launcher's safeguards, the Wi-Fi start failure,
NewPipe from the flash, automatic filesystem recovery, boot time and
responsiveness, battery and sleep, unneeded services, memory, the
standalone start, and an Alpha 0.1 milestone; no destructive flash change,
no untether.  Later the same morning: hardware video decoding, as an
investigation (VIDEO_ACCELERATION.md).

- **NewPipe from the flash store** (system image read from the tablet's
  flash, `/data` in memory over the seed, cable attached only to watch):
  360p 28.9-29.9 frames a second, 480p 29.6-30.0 embedded and 29.2-29.9
  full screen, no audio underrun in any window
  (`ipad-runs/20261204-alpha/newpipe-flash-*.txt`).  The same numbers as
  over the cable.
- **Why the tablet was slow on its own flash: the image was in memory
  twice.**  A round of twelve application starts and switches
  (`android/scripts/appswitch.sh`) took 128-142 s, with some task waiting
  for memory 70% of that time, and 300,000-390,000 pages read back that had
  been dropped.  The flash was hardly involved (0.3 MB/s): `mount -o loop`
  reads an image file through the page cache, so the whole compressed
  system image (192 MiB) and seed (27 MiB) sat in memory beside the pages
  decompressed from them -- 220 of 468 MiB -- and Android's own pages were
  evicted and decompressed again without end.  `MemAvailable` said 190 MiB
  free throughout; it was counting the copy.
  `android/target/slate-loop.c` mounts an image file through a loop
  device with direct I/O.  **On the iPad** (launcher and tool copied into
  the running tablet's memory, Android restarted, old kernel): the same
  round in **93-97 s**, 86,000-99,000 pages read back, waiting for memory
  38-46 s; coming back to an application that was open: Settings 11.5 s
  -> 1.5 s, NewPipe 8.9 -> 2.0, the clock 6.7 -> 0.6, the browser 7.4 ->
  5.2.  The first round after a boot is not faster (138 s): everything is
  read from the flash once, at the flash's 8.9 MB/s.
- **Not the answer:** `vm.swappiness` 180 and 200 made it worse (146 s,
  174 s).  It stays at 100.
- **What is now read from the flash, and the block size.**  With direct
  I/O a round read 324 MiB of system image to bring back 337 MiB of
  pages: twice what full use of each 128 KiB block would need.  The
  standalone pack is now made with 32 KiB blocks (197 MiB against 188;
  `standalone.sh`, `SFS_BLOCK`).  *Not yet on the tablet, not yet
  measured.*
- **The kernel's console.**  Every kernel message went out of the serial
  port nobody listens on, a character at a time (earlycon with
  `loglevel=8 ignore_loglevel`): the audit lines of a permissive SELinux
  are 20 ms apart in the log for that reason.  Switching it off at run
  time made no measurable difference to application starts (three runs
  each way), so it was not the cause of the slowness above; the Android
  edition's command line is quiet now all the same (`quiet loglevel=3`;
  `SLATE_ANDROID_CONSOLE=verbose` brings it back).
- **Automatic recovery, on the iPad.**  Android on the cable store with
  the new launcher; a script wrote files with random content, recorded
  each one's SHA-256 in a manifest only after `sync`, and after 30 s the
  data disk was disconnected under the mounted filesystem (`nbd-client -d`:
  what is not on the disk by then is lost, as at a power cut).  Android
  stopped and started: `e2fsck -p` replayed the journal, the launcher
  said so, Android booted, and **53 of 53 files in the manifest were whole**
  (55 existed at the cut; the two newest had not been promised).  An
  earlier cut under Android's own writes alone: journal replayed, clean
  (`ipad-cut-test.txt`).  Not covered on hardware: damage beyond what
  `-p` mends (emulator only: the launcher starts in memory and says so).
- **Image 31**: without ART's debug build (9 MB) and the MTP documents
  provider; `cameraserver`, the CAS HAL and `storaged` stopped once the
  boot has completed (the camera service is off in the framework, so
  nothing asks for the native one).  On the iPad over the cable: boots,
  no crash, the three gone.  There was not much else to remove: the image
  was Wi-Fi-only already (no RIL, no voice or SMS, no Bluetooth, no
  camera, no NFC).  Telephony's packages stay, because applications ask
  `TelephonyManager` questions and must get answers; the VR service
  stays, because SystemUI in 8.1 dereferences it without a check.
- **The Wi-Fi start failure.**  The log of 2026-12-03 shows it began at
  the moment the launcher took `wlan0` down, with the host driver's
  buffer check failing four times in a row ("could not be realigned");
  brcmfmac then read every register one word late and the chip hung.  What
  made the check's own reads fail was not recorded.  Changes
  (`sdhci-apple-s5l.c`): the check retries after telling the card to
  stop sending (an I/O abort for both functions) and logs why it failed;
  **while the buffer is not known to be in step no data transfer is let
  through** (an error instead of stale data); counters a watcher can
  read; a fault injector (`inject`).  The launcher's guard reads the
  counters every ten seconds and, if the bus is out of step or throwing
  errors by the dozen twice running, turns Android's Wi-Fi off, unbinds
  and binds the controller, and turns it on again -- what was done by
  hand that evening.  brcmfmac loses its debug build, which is what
  printed 100,000 lines.  *Built; the next entries say what the iPad
  did.*
- **Battery log**: the guard writes a line a minute to
  `/run/slate-android/battery.log` (`slate-android battery`).
- **Video**: the software decoder measured at 480p (30.1 frames a
  second, on time), 720p (15.1, half the frames dropped, 42 ms late) and
  1080p (0.2); the hardware decoder investigated and not attempted
  (VIDEO_ACCELERATION.md).

### 2026-12-04, midday: the new kernel on the iPad -- the Wi-Fi bus, tested with its fault

Two boots from the computer (the owner tapped Jailbreak and pressed Home
for each): bundle 50b2041f, then e1a6220c with one more fix.  Evidence:
`ipad-runs/20261204-alpha/wifibus-*.txt`, `wifi-restarts-8.txt`.

- **Boot**: Android's boot completed 45-47 s after the kernel (image 31,
  cable store, quiet console), 40-42 s after Android's init; no fatal
  exception.
- **The fault is real and happens at every start.**  On each of the
  three kernel starts today the driver logged, at 1.7-1.8 s, "data
  buffer one word late after an error: realigned (1)": the state that
  hung the chip on 2026-12-03 occurs during card initialisation as a
  matter of course, and the check puts it right.  What made the check
  itself fail that evening is still not known.
- **Injected faults** (`android/scripts/wifibus-test.sh`):
  1. a read left unread across a reset: realigned, the gateway answers;
  2. the same with the check failing once: "could not be realigned",
     then realigned at the next transfer, 0 transfers refused, the
     gateway answers;
  3. the check failing for good: the bus refuses data (an error to
     brcmfmac instead of stale words), the launcher's guard sees it at
     its next look and unbinds and binds the controller.  **On 50b2041f
     the chip did not come back** ("SB chip is not supported"): the
     buffer was still one word late after the bind and nothing checked
     it before the chip's ID was read.  The driver now checks once
     before the first transfer after it takes the controller.  **On
     e1a6220c**: fault at 90.8 s, the guard's restart at 106 s, the
     controller bound at 116 s, "realigned", the chip back 1 s later,
     the gateway answering again without anyone touching the tablet.
- **Eight restarts of Android in a row** (e1a6220c): boot completed in
  42-44 s each time, the gateway answered 50-54 s after each start,
  the bus counters did not move, no guard restart was needed, no fatal
  exception.  Yesterday's failure was at exactly this step (an Android
  restart after `wlan0` was taken down).
- Not covered: a failure of the chip that is not this bus fault; more
  than eight restarts; the same on the tablet's own flash with no cable
  (it runs the same kernel code, and is to be seen after the install).

### 2026-12-04, midday: the video decoder identified; two investigations stopped

- The decoder block powered by hand, its ID read, powered off: an
  Imagination core, ID `0x03039bc7`, revision 3.0.7
  (VIDEO_ACCELERATION.md section 8.5).  Experimental; nothing of it in
  the build.  The comparison with the open drivers and the public
  firmware was stopped by the assistant's safety system and not done.
- Apple's own firmware for it cannot be had within the owner's
  conditions (section 7).
- Starting without the Jailbreak tap: on hold, by the owner
  (STANDALONE_INSTALL_PROPOSAL.md section 8).  The Carbon start is
  unchanged.  Carbon's exploit hung twice today ("Exploiting"); a
  restart of iOS and a second tap got through each time.
- CoolBooter (a dual-boot tool for jailbroken iOS, looked at on the
  owner's request, not installed): its site publishes **no partitioning
  documentation** -- a landing page, a warning that failures can cost
  data and need a factory reset, and a link to a deprecated source
  archive of its partitioner.  Nothing to assess, and nothing changed.

### 2026-12-04, early afternoon: the system image's block size, measured

`android/scripts/blocksize-test.sh "128 64 32" 2` on the iPad (bundle
e1a6220c, image 31, the image file over the cable through `slate-loop`
with direct I/O, `/data` in memory over the seed -- the arrangement of a
start from the flash).  Each run: six applications started in turn, twice
round (`appswitch.sh`).  Raw: `ipad-runs/20261204-blocksize/`.

| SquashFS block | image size | run 1 / run 2, wall | read from the image file | waiting for memory ("some") |
|---|---|---|---|---|
| 128 KiB (as installed until now) | 196.0 MB | 119 s / 93 s | 459 / 340 MiB | 63 s / 42 s |
| 64 KiB | 200.9 MB | 88 s / 77 s | 257 / 189 MiB | 38 s / 30 s |
| 32 KiB | 204.8 MB | 84 s / 71 s | 202 / 136 MiB | 37 s / 25 s |

- 64 KiB against 128 KiB: 22% less time and 44% less read, on the mean of
  the two runs.  A page fault brings in a whole compressed block; with
  468 MB the smaller block wastes less memory on neighbours nobody asked
  for, and so evicts less.
- 32 KiB against 64 KiB: a further 6% in time and 24% in reads, for
  3.9 MB more image.
- **Chosen for the pack: 64 KiB.**  iOS's System partition has 11 MiB
  free; the 64 KiB image is the size of the one installed now, and the
  32 KiB one would take a third of what is left for a small gain.
  `SFS_BLOCK` in `standalone.sh` stays settable.
- No fatal exception in any run.  Two runs each is a small sample, and
  the order of the runs was fixed (128, 64, 32), so later runs may have
  profited from a warmer NFS server; the differences between 128 and 64
  are larger than between the two runs of one size, those between 64 and
  32 are not.  The script's boot-time line repeated itself for the third
  image and is not used.
- Not yet installed on the iPad: the next standalone installation.

### 2026-12-04, afternoon: the 64 KiB image and the fixed kernel on the tablet's flash

Installed through iOS (IOS_MODIFICATIONS.md rows 14-17), started with
`linux` on iOS and Home; the cable stayed in to watch.

- **The installation found a limit of its own.**  The store went in as
  before.  The boot files did not: the port's installer writes the new
  kernel beside the old one, and System has had 10 MiB free since the
  seed was added.  It stopped at "No space left on device" with a
  partial `/kernelcache.new`; the old boot files were whole.
  `ios-standalone.sh boot-install` now clears such a remnant and, when
  there is no room for two, removes the old `/kernelcache` first (it is
  Slate OS's file; iOS starts from its own).  Second run: all six files
  verified by size and SHA-1.
- **With the cable in and the computer's store up, the tablet takes the
  computer's store** (`STORE_KIND=auto`), so this start ran from the
  cable at first: boot completed 45 s after the kernel.  Android was then
  stopped and started with `STORE_KIND=flash`:
  - the flash mapped in 5.9 s, 0 bus failures;
  - `system.sfs`, `data-seed.sfs` and `ramdisk.img` read through the
    flash reader are **byte for byte the pack** (SHA-256);
  - boot completed 47 s after Android's init, 87 MiB of the image read;
  - Wi-Fi on, the gateway answers; the bus's daily one-word-late buffer
    at 1.7 s, realigned.
- **Application switching from the flash**: 76 s and 74 s for the round
  that took 128-142 s on the flash yesterday (128 KiB blocks, the image
  cached twice); 212 and 169 MiB read from the image; some task waiting
  for memory 22-26 s.  The same as over the cable.  A first run of 159 s
  is not counted: I had just read the whole image through the page cache
  to check its hash, and the copy was in the way.
- **NewPipe from the flash** (`ipad-runs/20261204-alpha/newpipe-flash-64k-360p-480p.txt`):
  360p 30.0-30.3 frames a second at 47-54% of the two cores; 480p
  29.9-30.1 at 64-65%; no audio underrun in any window.
- One entry in the crash log, and it is the test's: `uiautomator dump`
  run from a root shell without `EXTERNAL_STORAGE` dies in its own
  static initialiser.  No application and no service crashed.
- **Not yet seen with this installation**: a start with the cable out
  (the owner's tap, then Home), which is what selects the flash without
  help; battery use, sleep and wake with the cable out.

### 2026-12-04, 14:00-14:30: battery, sleep and wake with the cable out

The owner pulled the cable with NewPipe playing 480p from the flash,
pressed Power after about a quarter of an hour, Power again a quarter of
an hour later, and plugged in.  Their report: dark on Power, back on
Power, touch working.  The tablet's own record
(`ipad-runs/20261204-alpha/battery-sleep-wake-summary.txt`, the gauge
read once a minute):

| phase | average | power | a full charge would last |
|---|---|---|---|
| NewPipe 480p, screen on | 708 mA | 2.9 W | about 9 h |
| screen on, nothing playing | 466 mA | 1.9 W | about 14 h |
| asleep (backlight 0) | 410 mA | 1.7 W | about 16 h |

- 100% to 97% in 30 minutes; 30.5-31.7 C.
- Android's event log has the sleep (screen off 04:13:10 UTC) and the
  wake (04:28:24), 15 minutes apart.  After it: Wi-Fi answers, the bus
  counters are where they were, no new crash.
- **Sleep saves little**: there is no suspend, so only the backlight and
  the drawing stop.  A tablet left asleep is empty in under a day.  That
  is a limitation to state, not a fault found today.
- Charging from the computer's port after the test: +509 to +528 mA,
  status Charging, Android says USB powered.
- Not run: a full discharge, a full charge, a wall charger.

### 2026-12-04, 14:30-14:46: a start with the cable out, on the new image

- The owner restarted into iOS, pulled the cable and applied the
  jailbreak.  **Twice it did not go over to Slate OS in the time they
  waited.**  Looked at from the computer on the third (nothing changed on
  the iPad): the daemon was running and waiting for iOS to settle, with
  the load average at 10 where it wants under 3; it fell to 3.7 over
  three minutes.  The daemon writes nothing to its log until it acts, so
  what happened on the first try cannot be said for certain: iOS
  restarted at 14:35, by the jailbreak failing or by hand.  INSTALL.md
  said "about 40 s"; it now says what the wait is and that nothing shows
  it.  A line in the log at the start of the wait would have settled it;
  the daemon on the iPad was not touched today.
- Cable out at 14:40.  The start, from the tablet's record read after the
  cable went back (`ipad-runs/20261204-alpha/cold-start-no-cable.txt`):
  "store: no computer on the cable", the flash mapped at 10.7 s, Android's
  boot completed 44 s after its init and **55 s after the kernel**, 85 MiB
  of the image read, no entry in the crash log, the bus's one late buffer
  realigned, Wi-Fi up.
- The owner: video smooth at 360p and 480p; a 720p60 stream at about 12
  frames a second (their estimate).  That is the software decoder's
  ceiling, as in VIDEO_ACCELERATION.md.
- Alpha 0.1: ALPHA_0.1.md, milestone `ipad-alpha-0.1-20261204`.

### 2026-12-04: the publication, and a build from a fresh clone of it

The clean publication repository (`/mnt/development/SlateOS`, the fork's
own files, upstream fetched at a pinned commit) was pushed to the owner's
private GitHub repository after their approval.  Then, from fresh clones
of GitHub (`/mnt/development/SlateAndroid/clonetest/`, its own AOSP tree
and an empty compiler cache):

| step | result |
|---|---|
| `git clone`, `./fetch-upstream.sh` | the development tree, but for the 11 files the publication changes |
| tests | the UI's pass; 9 of 11 Python tests pass, two of upstream's need `unicorn` and `pyusb` |
| the Linux shell | builds |
| flash tools; kernel and boot bundle (Android edition) | build (5.5 minutes) |
| the GPU driver for Android | builds; byte for byte the development build |
| AOSP 8.1.0_r81 from nothing | synced (40 GB), 13 patches applied, **built in 41 minutes**; of the 1395 files in `/system`, 1393 are byte for byte those of image 31 that runs on the iPad; the two others are `build.prop` (the build date) and `adbd` |

Four things failed first and were fixed, in both repositories:

- the weather test had not been kept up with the code (it failed here too);
- upstream's `test-base-netconfig.py` lacked a file in its stand-in tree;
- the shell's build needed the owner's artwork, which is not in git: it
  now draws a stand-in mark;
- **frameworks/base patch 0005 could not apply to a pristine tree**: it
  carried patch 0003's block a second time.  The working tree had both in
  already, so no build here had ever applied it.  A clone could not have
  built Android at all.

Not run in the clone: `./cascadia k93 firmware` (Apple's firmware files,
made from an IPSW), so its boot bundle has no Wi-Fi, touch or GPU firmware;
a boot of the clone's image (its files are those of the image on the iPad).

### 2026-12-04, 15:15-16:25: the release tests -- repeated starts with the cable out

The owner made each start (Jailbreak, wait, Home) with the cable out and
put the cable back once Android was up; the tablet's own record was read
then (`ipad-runs/20261204-release/`).  Between starts the tablet stayed
on the cable until ten minutes had passed, which is the hand-over
guard's interval.

| | result |
|---|---|
| 15:31 | **no start.**  The daemon handed over ("iOS settled after 185 s"), and iOS panicked: panicked task `kloader`, "kernel abort type 4".  iOS restarted itself 13 s later.  The owner tapped Jailbreak again at 15:33 and the guard answered "handed over 444 s ago and iOS is back: staying this time": nothing happened for as long as they waited |
| 15:45 | the flash ("no computer on the cable"); boot completed 59 s after the kernel; no crash; Power slept and woke it |
| 16:02 | the flash; 58 s; no crash |
| 16:16 | the flash; 56 s; no crash |

- **The loader's crash is not new, only newly seen for what it is.**
  iOS keeps its panic reports: `kloader` is the panicked task twice, on
  2026-12-03 at 23:05 and today at 15:32, in about 18 runs.  (Today's
  14:36 panic was the jailbreak's exploit, in WebKit.)  The loader is
  Cascadia's; nothing was changed for the release.  INSTALL.md and
  RECOVERY.md now say what the owner sees and what to do: wait out the
  guard's ten minutes, restart iOS, tap again.
- **The instructions failed the owner twice today**, and both are fixed
  in INSTALL.md: "about 40 s" for a wait that can be minutes, and "when
  the screen goes dark", which also describes iOS's auto-lock.  The rule
  now: whenever the screen is black, press Home; the lock screen means
  keep waiting.
- Charging, between the starts: 100% and the current at 0.  No wall
  charger was to hand.
- The other release checks, on the computer: the two missing Python
  modules installed (10 of 11 tests pass; the eleventh is Cascadia's and
  takes a decrypted boot loader as its argument: not run); the build
  container builds from its Dockerfile with no cached layer; `adbd`
  differs between the clone's build and this tree's in 27 bytes -- the
  build number in its version string (this tree's `adbd` was last linked
  on 2026-12-02), and the build ID and debug-link checksum that follow;
  101 relative links in the published documents resolve; the final audit
  of the publication's whole history found nothing private.

### 2026-12-04, evening: after the release -- a start lost to the instructions; a loader refusal; the boot splash for Alpha 0.2

**A start lost (16:44).**  The hand-over ran and the loader did not
crash; within 45 s the tablet was restarted with Power + Home, and iOS
came back.  The cause is the instructions: they promised "white text on
black" after the Home press, and RECOVERY.md said to restart after 30 s
of darkness.  This release's kernel is quiet, and fbcon shows no logo on
a quiet boot (`fbcon.c`: `console_loglevel <= CONSOLE_LOGLEVEL_QUIET`
sets `FBCON_LOGO_DONTSHOW`), so **nothing at all is drawn between the
Home press and Android's boot animation**.  INSTALL.md and RECOVERY.md
are corrected (on `main`; the tag is as it was).

**Known issue: "failed to get kernel_base".**  In the iOS session that
followed (jailbroken again at 16:46, the hand-over's guard having kept
iOS), `ios-standalone.sh start` from the computer ran the loader twice,
at 17:02 and 17:04.  Both times it printed "failed to get kernel_base"
and exited; iOS went on.  It is the first time the message is in its
log.  Not investigated: the loader is Cascadia's, and how it finds the
kernel is not something this project looks into.  After a restart of
iOS and a new jailbreak the usual route is open again.  Recorded in
ALPHA_0.1.md (4a), INSTALL.md and RECOVERY.md.

**What a boot splash could cover (for Alpha 0.2; nothing built yet).**
The start, by who could draw:

| phase | length | what is on the screen now | what could be |
|---|---|---|---|
| iOS, waiting for the hand-over | 1-8 min | iOS, nothing of Slate OS's | nothing from Slate OS's side; an iOS-side notice would be a separate program on iOS |
| Home press to the kernel's start (the loader and iBEC read a 38 MB kernel) | not measured; about 10-15 s by subtraction | black | **nothing without changing the boot loader, which this project does not do.**  It can be shortened (30 MB of the kernel file is the root filesystem) and it has to be measured |
| kernel start to 0.46 s | 0.5 s | black | -- (no framebuffer driver yet) |
| 0.46 s (the framebuffer console) to stage 2 at 2.6 s | 2 s | black: no text (quiet) and no logo (fbcon drops it on a quiet boot) | **a Slate OS mark as the kernel's logo**: `CONFIG_LOGO` is on already; needs the mark as a 224-colour image and a one-line change so that a quiet boot keeps the logo.  Static |
| stage 2 (2.6 s) to Android's boot animation | about 10-15 s | black; the launcher unbinds the text console at 4.3 s | **`slate-splash`**, which exists: the Linux edition's splash (`ui/tools/slate-splash.c`, 299 lines, straight on the framebuffer, a bar that follows `PERCENT ID` written to `/run/slate-splash`).  Stage 2 starts it only when the Linux shell is installed; the Android bundle leaves both out |
| Android's boot animation to the launcher | about 35 s | AOSP's animation | as now, or Slate OS's own animation (cosmetic) |

So the proposal for 0.2: the splash program in the Android bundle,
started by stage 2, with the launcher reporting its real steps (looking
for a store, reading the tablet's flash -- 6 s of it --, mounting the
images, starting Android) and ending it when Android's composer takes the
screen; before it, the kernel's logo.  What stays black is the loader's
part before the kernel, which only the instructions can cover.

To find out on the iPad before building anything: how long the loader's
part is (the Home press against the kernel's first timestamp), and
whether the backlight is on in it.  Open: which mark -- the stand-in the
build draws, or the owner's artwork, whose licence is not settled.

### 2026-12-04, 17:15-18:40: Alpha 0.2 -- the boot splash, built and measured on the iPad

Branch `android-alpha-0.2`; Alpha 0.1 (`v0.1.0-alpha`, `android-experimental`,
the milestone `ipad-alpha-0.1-20261204`) is as it was.  Evidence:
`/mnt/development/SlateAndroid/ipad-runs/20261204-splash/`.

**What was built** (`android/splash/README.md` has the steps and the
hand-over):

- `ui/tools/slate-splash.c` gained a plain variant (`-DSLATE_SPLASH_PLAIN`):
  "Slate OS" in white on black, a bar, one line of text; no artwork, no
  fade, no greeting.  Its first frame is drawn before it sleeps.
- Stage 1 (`devices/a5/initramfs/init`) starts it first thing in the
  Android edition.  Stage 2 and `slate-android` write the step they have
  reached to `/run/slate-splash`; the bar moves when a step is reached
  and at no other time.  The percentages are where the steps fell in the
  17:10 start below.
- The launcher's guard watches for Android's `vold`, `surfaceflinger` and
  `bootanimation` processes (one `pidof` a quarter of a second, for the
  next of the three) and, when the last exists, tells the splash to stop
  and leave its picture.

**Two things in Android wiped the screen long before it had a picture.**
Found by reading the panel back over ssh once a second while Android
started (a rehearsal: the new splash and launcher copied into the running
tablet's RAM, nothing installed):

1. gralloc's `mapFrameBufferLocked` clears the framebuffer when it first
   maps it, which SurfaceFlinger causes as it starts.  Seen as black from
   SurfaceFlinger's start on.  Removed
   (`android/patches/hardware/libhardware/0002-*`): this allocator never
   draws on the framebuffer here, `hwcomposer.k93` does.
2. `bootanimation` swaps one black frame as soon as it runs, and its
   first picture comes seconds later.  `hwcomposer.k93` now composes
   frames that are black all over without copying them to the panel
   until the first that is not, which goes out whole.

A first attempt (skip frames with no layers) did nothing: the black was
not SurfaceFlinger's empty frame.  After both changes the read-backs show
the splash, then the animation, and no black frame between -- in the
emulator and on the iPad's panel.

**Timings, all on the iPad, in seconds after the kernel's start** (the
kernel's own clock in its log; Android's events from its event log).

Cable out, everything from the iPad's flash:

| | Alpha 0.1 (17:10) | Alpha 0.1, the four release starts | Alpha 0.2 (18:35) |
|---|---|---|---|
| first thing drawn | Android's animation | the same | **the splash, 2.03** |
| stage 1 starts | 1.89 | | 1.76 |
| stage 2 starts (stage 1 waits for a cable that is not there) | 4.14 | | 4.17 |
| the launcher starts | 4.30 | 4.1-4.3 | 4.39 |
| the flash is mapped | 10.69 | 10.5-10.9 | 10.87 |
| Android's init starts | 12.29 | 12.2 (one of them) | 12.36 |
| the boot animation's service starts | 18.52 | | 18.88 |
| the splash stops and leaves its picture | - | - | 19.19 |
| zygote starts | 19.38 | | 19.55 |
| the animation says it is shown | 21.99 | | 22.32 |
| the screen is enabled | 55.68 * | | 50.72 |
| Android's boot completed | 63 * | 55, 56, 58, 59 | **57** |
| ... after Android's init | 51 * | 44, 45, 46, 46 | **45** |

\* The 17:10 start is not a clean one: Android's system server died once
during it (`IllegalStateException: cannot interact with a closed
instance` in ActivityManager, at about 42 s) and zygote started it again.
Seen once; not looked into.  The release starts are the baseline for the
total.

Cable in, the installed boot files, the computer's store (the same route
both times):

| | Alpha 0.1 (17:54) | Alpha 0.2 (18:06) |
|---|---|---|
| first thing drawn | Android's animation | the splash, 1.97 |
| stage 2 starts | 2.39 | 2.61 |
| Android's init starts | 4.50 | 4.55 |
| the boot animation's service starts | 10.81 | 11.12 |
| the animation says it is shown | 14.47 | 14.53 |
| Android's boot completed | 44.5 | 45.0 |

So the splash costs a quarter of a second in stage 1 (the Volume Up
check and its start) and about a third more by the boot animation; in the
total it is inside the spread of Alpha 0.1's own starts.

What the numbers do not say:

- **"The animation says it is shown" is not its first picture.**  In the
  cable test (17:57; the bundle from RAM, panel read back seven times
  during the start, which slows it) the animation reported 17.58 s and
  the panel still held the splash at 20.8 s; the animation was there at
  23.7 s.  So before the splash the screen was black for some seconds
  longer than the animation's own figure, and with it the splash's last
  picture stands still for that long.
- **The Home press to the kernel's start was not separated.**  iOS left
  the USB bus at 17:53:37.2 and the kernel started at 17:53:56.0 (+-0.6):
  18.7 s that hold the owner's reaction to the black screen and the
  loader's work.  The loader does not appear on USB, so the cable cannot
  tell the two apart.  The loader's part is 18.7 s at most; the splash
  cannot cover any of it.
- What the owner saw on the glass was not reported back; "no black frame"
  is from the framebuffer's contents.  The backlight is not in them.

**The starts of the new build on the iPad**, in order:

| time | how | result |
|---|---|---|
| 17:31-17:42 | three rehearsals over ssh on the running tablet (splash and launcher in its RAM) | the steps advance on the panel; the third, with the new image, has no black frame |
| 17:57 | the cable test the owner asked for first: the bundle from RAM (kDFU), the new image from the computer | splash at 2.03 s, held at 14.35 s, animation next; boot completed at 47 s (the store answered at the second try, 2 s; and the read-backs) |
| 18:02-18:05 | installed through iOS: `boot-install`, then `MARGIN_KB=8192 ... store-install` (the first try without the margin stopped before removing anything) | every file's checksum as in the pack |
| 18:06 | started from iOS with the cable left in | the computer's store; the cable-in column above |
| 18:12 | cable out (the daemon's hand-over) | from the flash; splash at 2.10 s.  The cable went back in at 51 s and the timing script then polled the tablet through the launcher's start: completed at 81 s, not a fair total.  Up to the package manager it was 0.9 s behind the 17:10 start |
| 18:17-18:27 | a data seed made on the new image (two starts on the seed's working copy, `e2fsck`, `seed`, `pack`), installed | it was thought to be the reason for the 81 s.  It was not: the first start of the working copy on the new image took 42 s after init, the second 41 |
| 18:28 | started from iOS; the cable pulled after the Home press | began on the computer's store, which then went away: the kernel reports its network block devices stuck for 30 s, and Android went on when the cable came back (completed at 81 s).  The splash stood at "Android: system services" meanwhile.  Not a measurement |
| 18:35 | cable out before the jailbreak tap, back in at 174 s | **the clean one: the right-hand column of the first table** |

One hand-over was lost to the jailbreak's own exploit (Carbon crashed iOS
at 18:23; iOS came back, the next tap worked).

**The instructions, again.**  Two starts were spent because "unplug, then
press Home" at the black screen is two things at one moment, and the
Home press is the habit.  What worked: the cable out before the
jailbreak tap, and back in a full minute after the launcher.

**State of the tablet.**  It now carries the Alpha 0.2 development build:
`/kernelcache` from this branch's bundle (39,123,548 bytes) and `/slate`
with the new image and seed.  Alpha 0.1's files are in the milestone
(`pcless/`, `standalone/`), checked against their checksums before the
store was touched; putting them back is `boot-install` and
`store-install` from those.  The computer's store has the new image; the
Alpha 0.1 one is the milestone's.  Nothing of this branch is published.

**Not done.**  More than one clean cable-out start of the new build.  A
start with Volume Up held (no splash).  The failure text ("Android could
not be started") on the tablet.  The kernel's logo before stage 1.
Progress inside the six seconds of reading the flash.

### 2026-12-05: flat after a night asleep; prebuilt images (investigations, nothing run on the tablet)

The owner left the iPad locked in Android overnight and found it flat.
It was on a charger, away from the development computer, for all of
this entry: **nothing here was measured or tested today.**

- **Power** (POWER_MANAGEMENT.md).  The night matches the 410 mA measured
  asleep on 2026-12-04 (16 h from full).  From the source and the
  tablet's saved kernel log: the processors idle properly (CPU0 in WFI,
  CPU1 powered down, tickless), so the drain is not a spinning idle
  loop.  There is no suspend in the kernel, no frequency scaling, and no
  driver of the port has suspend or runtime-PM hooks; asleep, only the
  backlight and the drawing stop.  Wake locks cannot be the cause:
  nothing ever suspends for them to block.  Where the 410 mA goes is
  not known.
- `android/power/power-probe.sh` (new, syntax-checked only): five phases
  with the cable out, to split the current between Android's own
  activity, Wi-Fi, CPU1 and the hardware's floor.  Its last phase is
  also the most that suspend-to-idle could save as the drivers stand.
- **Prebuilt images** (PREBUILT_DISTRIBUTION.md).  The Android system
  image holds nothing of Apple's and could be a release asset; the
  kernel file cannot as built, because the outer Linux and its firmware
  are inside it.  The user-side provisioning script is upstream's
  firmware step; Slate OS would add a packer.  Whether the boot loader
  passes a larger ramdisk through (the way to keep firmware outside the
  kernel file) is untested.
- Nothing was pushed or published; Alpha 0.1 was not touched.

### 2026-12-05, 17:00-17:40: the power probe on the iPad

- Before it: the development computer's USB had to be restarted (a
  stuck `usbmuxd` from 2026-12-01 held the bus; the owner rebooted).
  Android was then started from the flash with the cable in, by
  stopping the store's container first: "a cable, but no store on the
  computer after 20 s", then the flash.  Boot completed, no crash.
- `power-probe.sh 240`, cable out, 48 to 46%
  (`ipad-runs/20261205-power/power-probe-1.txt`): screen on 455 mA;
  asleep 436; Wi-Fi off 406; CPU1 offline 406; all of Android's
  processes stopped 406.  The processors were 99.3% idle or more in
  every phase; no wake lock was held.
- **So the drain asleep is hardware left on, about 406 mA (1.5 W), and
  not Android.**  Suspend-to-idle would save nothing as the drivers
  stand.  POWER_MANAGEMENT.md has the table and what follows from it.
- **The last phase broke Android**: after its processes were continued
  the system server restarted every 11 s (keystore not registered; the
  service manager had been restarted, cause not found, the kernel log
  had wrapped: `dmesg-after-probe.txt`).  `setprop ctl.restart keystore`
  ended it after about nine minutes of looping; Wi-Fi was switched back
  on by hand.  The phase is now opt-in.
- Left as found: both cores online, screen timeout 60 s, Wi-Fi
  connected, the store's container running again.

### 2026-12-05, 18:00-20:45: the GPU powered down when idle; the panel, the ports, Wi-Fi

- By hand first, on the running tablet (cable in, the gauge's charging
  current, A against B in rounds): the GPU's power gates off against on
  about 72 mA; its clocks gating themselves against forced on about
  50 mA; the firmware's "idle" command nothing.
- **A mistake with a cost**: gating the audio block's clock by hand
  froze the iPad. The owner reset it (Power and Home) and jailbroke
  again. Nothing was written to the flash; the Android session was
  lost. The helper now refuses that gate.
- The driver change (POWER_MANAGEMENT.md, section 7):
  `apple_sgx.idle_off_ms` and `apple_sgx.clock_mode=2`, set for the
  Android edition in `devices/a5/cascadia`. Files:
  `devices/a5/patches/files/drivers/gpu/drm/apple-sgx/apple_sgx.h`,
  `apple_sgx_hw.c`, `apple_sgx_drm.c`.
- Started on the iPad from the cable (`ipad-boot.sh`, the owner
  pressed Home): powered down 4.5 s into the start; Android up, no
  crash. The owner reported no picture: the backlight was at 80 of
  2047 (Android's dimmed level); raised, the picture was there.
- Tests, all passed: the game opened and closed 10 times; 10
  sleep/wake cycles with the game in front; a 480p clip after 10 more
  cycles at 30.3 frames a second with none dropped; the game's frame
  rate the same with automatic clock gating (29.3 against 29.5).
- Asleep, by hand: the stream to the panel stopped, the link's clock
  stopped, the panel's supply off and on again: nothing measurable.
  The unused ports' clocks off: nothing. **UART5 is the battery
  gauge's**; gated, the gauge stopped answering until it was put back.
- Wi-Fi: Android's own sleep policy did not switch it off in a minute
  asleep with the cable in. Settings put back as found.
- **Not done**: the measurement with the cable out; touch after waking
  (the owner); a start with the rebuilt bundle that has `clock_mode=2`
  as its default (built 19:48, not yet started); installation on the
  flash. The tablet's flash still holds the Alpha 0.2 splash build.
- Nothing was pushed. Branch `iphone4s-n94` was not touched.

### 2026-12-05, 20:45-22:00: the performance state; the display's gate; a session lost to the touch driver; USB

- The power manager's performance states (POWER_MANAGEMENT.md, 8):
  state 5 against the boot loader's state 2 saves about 16 mA and
  changes no processor speed. The display controller's gate found
  (`0x3f101064`, `0x3f10105c`): about 10 mA with the panel link.
- **A mistake with a cost**: the touch driver unbound and bound again
  to measure the digitizer. The driver has no remove; the bind failed
  and corrupted the kernel's misc-device list; a processor looped in
  `misc_open`; `slate-android stop` hung at unmounting `/data` (nothing
  was left unwritten: no dirty pages). The measurement with the cable
  out, which had just been started, could not run.
- On the session already lost: the USB controller's clocks stopped for
  8 s with the cable in. The link did not return. The owner reset the
  tablet by hand.
- Fixed and built (bundle 4da5bc1b, 21:50), **not yet started on the
  iPad**: `apple-z2.c` gets a remove and can no longer be unbound by
  hand; `apple-pmu-wled.c` gets the standby hook (performance state 5
  while the backlight is at 0), switched on for the Android edition
  with `apple_pmu_wled.standby=1`.
- `android/power/standby-probe.sh` and `pm.c`: the cable-out run, one
  phase a block. Written; it has not yet run to the end.
- The iPad is in iOS, not jailbroken. Its flash still holds the
  Alpha 0.2 splash build.

### 2026-12-06, 08:00-09:20: the cable test, the cable-out measurement, storage checks, image scan

The iPad now has the iocaste untether (installed by the owner): iOS
starts jailbroken, and the hand-over daemon runs at **every** start. The
`stay-in-ios` flag was set throughout and iOS stayed each time.

- **Bundle 4da5bc1b started from the cable** (Home pressed by the owner).
  The touch fix and the standby hook run: 25 of 25 sleep/wake cycles, a
  tone and a GPU start while dark, video unchanged afterwards, the
  digitizer off and on six times through `z2-boot`, touch events after.
  POWER_MANAGEMENT.md section 9.
- **Cable out, 21 minutes** (`standby-probe.sh`, first run to the end):
  378 mA as Alpha 0.2 runs, 275 mA with the two changes, 114 mA with
  everything tried. The panel is about 150 mA of the rest, and my hand
  sequence did **not** bring it back on: the screen stayed black until
  the restart, and the owner waited 25 minutes for a picture I had
  promised. The probe's header now says so.
- A second iOS device on the same computer made `usbmux.py` pick the
  wrong one. It now takes `IOS_UDID` or `IOS_USB_PRODUCT`; the two iPad
  scripts ask for product `0x129f`.
- Storage, read-only on the iPad plus the emulator:
  STORAGE_ARCHITECTURE.md section 11.7. The test file on Data is still
  there.
- `android/scripts/image-scan.py`: the scan of an image before it is
  given away. The store's image and a rebuilt one are clean. The rebuilt
  one carries `/vendor/etc/NOTICE.mesa.txt` (`android/gpu/notice.sh`).
  **The store's image was not replaced**: it is the one on the iPad.
- `android/ios/launcher/`: a home-screen icon for a one-off start,
  beside the daemon. Written and tested against stand-ins on the
  computer; **not installed**.
- Not installed on the iPad's flash: the new kernel. Not published:
  anything. The iPad is in iOS, jailbroken, flag set, its flash holding
  the Alpha 0.2 splash build of 2026-12-04.

### 2026-12-06, 09:25-09:50: the tested kernel on the flash; the launcher installed

With the owner's approval, after the cable test and the cable-out run.

- **Kernel.** `ios-standalone.sh kernel-install` (new): `/kernelcache`
  alone, written by iOS, read back and compared (sha256 `4b00d5b4...`,
  the container around bundle 4da5bc1b). The loader, device tree,
  ramdisk and `linux` command are the files of 2026-12-04, untouched;
  the patched loader was not rebuilt. The kernel it replaced (Alpha 0.2
  splash, sha256 `eefa38f9...`) is kept on the computer
  (`SlateAndroid/kernel-keep/`) and on the iPad
  (`/private/var/slate-recovery/`); `kernel-restore` puts it back from
  the iPad's own copy.
- The kernel has no panel power-off in it: the standby hook's only bit
  is the performance state.
- **Launcher.** `launcher-install`: the icon, `slate-launch`, its launch
  daemon (loaded). `launcher-test` on the iPad: a request while switched
  off and a request withdrawn in the 15 s were both refused under
  launchd. iOS's home-screen record lists the icon.
- `stay-in-ios` stays set: no start by itself; the icon is the only way
  in without a computer.
- **Not yet seen: the tap.** Whether iOS starts the icon's script,
  whether the instructions stay up, and the first start of the new
  kernel from the flash all wait for the owner's hands. Until then
  "installed" is all that can be said of either.

### 2026-12-06, 10:03: Slate OS started from the icon, on the new kernel from the flash

Record: `ipad-runs/20261206-launcher/` (the watcher's lines; the kernel
log, private).

- The owner tapped the Slate OS icon. 10:02:59 the helper logged
  "handing over to Slate OS"; 10:03:05 the iPad left USB; the owner
  pressed Home; **10:03:19 Linux answered, 8 s after its start**; Android
  had finished starting at 48 s. The owner: "it booted from the ios home
  screen really fast".
- So iOS 9.3.5 does start an app whose program is a shell script, and
  the request reaches the root helper. The stay flag was set the whole
  time: the icon is a start for one tap, as intended.
- The kernel that started is the one installed an hour earlier
  (`#36`, built 2026-12-05 11:50 UTC; `apple_pmu_wled.standby=1`; no
  `bind`/`unbind` on the touch driver). No kernel warning.
- **What this start was not:** the cable was in, so Android's store came
  from the computer ("store: the computer, on the cable"), not from the
  iPad's flash. The new kernel with the store on the flash, cable out,
  has not been seen yet.
- Not yet known: what the launch picture did on the glass (whether the
  instructions stayed up for the 15 s), and Home as a cancel.

### 2026-12-06, 10:06-10:12: the icon refused nine taps after a restart (my rule), fixed

- The owner restarted the iPad (iOS up 10:06:19) and tapped the icon
  nine times between 10:07 and 10:09. Each time the helper logged
  "handed over N s ago and iOS is back: staying this time" and did
  nothing. The owner: "it wont boot slate".
- Cause: `slate-launch` had copied the daemon's ten-minute rule. For
  the daemon that rule stops a loop of starts nobody asked for. For the
  icon it refuses the very thing the owner asked for, and shows nothing
  on the screen to say so.
- Fix: the rule is out of `slate-launch`. A tap cannot repeat by itself
  (the request is removed before the loader runs and ignored after 60
  s), and "one loader for each start of iOS" stays. Four stand-in cases
  on the computer; then only that one file replaced on the iPad, read
  back and compared. `slate-handover` not touched; stay flag set.
- Still a weakness: a refusal is invisible. The icon's program is a
  shell script and cannot draw. If the helper stays in iOS (busy,
  switched off, second loader in one iOS start) the owner sees the
  instructions and then the home screen again, with the reason only in
  the log.
- **After the fix:** the owner's next tap, 10:12:33 "handing over to
  Slate OS" (9 min 34 s after the first start, so the old rule would
  have refused it), the iPad off USB at 10:12:41, Linux answering at
  10:12:55 on the same kernel. Cable in: store from the computer.
  Record: `ipad-runs/20261206-launcher/launch-watch-2.txt`.

### 2026-12-06, 10:22-10:26: refused again, this time "iOS is busy"; the wait lengthened

- The owner restarted the iPad (iOS up 10:22:10) and tapped about a
  minute later. The helper waited its 125 s for the load to fall under
  3.0, saw 6.6, logged "iOS is busy ... staying" at 10:25:17 and did
  nothing. The owner: "still wont boot".
- The rule itself has a reason (a loader run at load 10 hung the wake on
  2026-12-03), but 120 s of patience was my guess and too short: iOS
  needs four to five minutes after a restart here. The daemon waits up
  to 480 s; the launcher now does too. Only `slate-launch` replaced on
  the iPad, read back and compared.
- Consequence for the owner: a tap soon after a restart is answered
  late (the screen goes dark by itself up to eight minutes later), not
  refused. Still nothing on the screen says so.

### 2026-12-06, about 10:29: started from the icon with the cable out (owner's report)

- The computer saw the iPad leave USB at 10:28:53 and nothing after:
  the cable was out. Everything below is the owner's report, **not read
  by the computer.**
- The owner: "its unplugged booting linux", then "about 18 seconds from
  android screen to hopme screen". So the new kernel, started from the
  icon, reached Android's home screen with the store on the iPad's own
  flash.
- The owner held the power button "while it was in the slate booter".
  What that did is not known; the start went on.
- Not yet known: the whole time from tap to home screen, touch and
  Wi-Fi in this session, the kernel log. The log is in memory only and
  is lost at a restart: it has to be read with the cable in before the
  iPad is restarted.

### 2026-12-06, 10:31: the cable-out start read by the computer: verified

The owner plugged the cable in at 10:31:27 with the session still
running (Linux up 105 s then). Record:
`ipad-runs/20261206-launcher/` (`launch-watch-3-cable-out.txt`; kernel
log and logcat, private).

| | |
|---|---|
| kernel | `#36`, the one installed at 09:32 (bundle 4da5bc1b) |
| store | "no computer on the cable" at 4.5 s; "the tablet's own flash (System:/slate)" at 11.2 s |
| flash reader | 1937 block groups by their tables, 7 page by page; read-only as before |
| splash to boot animation | 20.0 s after the kernel |
| Android's boot completed | 44 s after its init, **56 s after the kernel** |
| the owner's own figure | "about 18 seconds from android screen to hopme screen" |
| kernel warnings | 0 |
| touch | 139 interrupts by 10:32; the owner had opened Wi-Fi settings by hand |
| Wi-Fi | connected; 2 of 2 pings to the internet answered |
| power button under Linux | 0 interrupts: the owner's hold happened before Linux started (in iOS or under the loader) and left no trace here |

So: tap on the icon in iOS, Home once, and Slate OS runs from the
iPad's own flash on the new kernel with no computer. The stay flag is
still set; a restart returns to iOS.

Not measured: the time from the tap to the kernel's start (it depends
on how long iOS takes to settle), and the standby current of this
kernel in a flash session.

### 2026-12-06, 10:35-11:07: standby of the installed kernel, a flash session, cable out

- The owner slept the iPad and pulled the cable for 28.8 minutes
  (10:37:45 to 11:06:31 by the log). Mean 296 mA, median 276 mA, no
  kernel warning; the details and what they do not show are in
  POWER_MANAGEMENT.md section 10.
- The same session shows the flash only through a read-only block
  device with a read-only mount, and no MTD device.
- Meanwhile, on the computer: the three publications (draft pull
  request 2 and issue 3 at iphone-android, issue 81 upstream), the
  native launcher written, built and its helper tested with stand-ins,
  the draft of ALPHA_0.2.md.

### 2026-12-06, 11:26-11:40: the native launcher on the iPad, dry runs only

iOS back at 11:25 (the owner restarted it); `stay-in-ios: staying`.

- `launcher2-install`: the app, signed on the iPad with `ldid -S`, its
  helper and launch daemon, beside the first launcher, which was not
  touched. Started from the shell the program loaded, bound its
  libraries and ran: **the one-object linker's output works on iOS
  9.3.5.**
- The owner opened it: "it has slate OS and ready checks and a launch
  button". The app's own picture of its screen
  (`ipad-runs/20261206-launcher2/snaps/snap-00.png`) shows the title,
  edition, "Alpha 0.2 · Launcher 2.0", four green rows (installed with
  the kernel's date, session ready, iOS settled with its load, battery
  100% charging), the button and "Ready".
- With the root-only dry-run flag set the owner tapped through it:
  a full run ended at "Dry run ... Nothing was started"; Cancel
  cancelled after 1 s; leaving the app with Home cancelled after 2 s.
- **One start was wrongly withdrawn** ("the app went away after 0 s")
  with the app open. Cause, found when the re-test also went wrong: the
  stand-in heartbeat loop of my first `launcher2-test` was still running
  on the iPad nine minutes later (ending the ssh session does not end
  it). Its truncate-then-write of the heartbeat file left the file empty
  for a moment every second, and the helper read it then. The same loop
  kept the file fresh when no app was open, so a start "with no app in
  front" ran to the (dry) hand-over. **Had the dry-run flag not been set,
  that case would have started Slate OS during a test.** The flag did
  what it is for.
- Changes: the test's loop stops on a stop file, writes atomically, and
  the test checks that none is left; the app writes its heartbeat and
  cancel files by rename; the helper takes an unreadable heartbeat for
  gone only the third time running; a cancel carries the request's
  number and one for another request is ignored.
- `launcher2-test` after the changes, on the iPad: check ready; start
  with no app withdrawn; cancel after 4 s; a cancel for another request
  ignored, then the right one honoured; an uncancelled start to the dry
  run after 9 s. No loop left.
- Not yet done: the owner's taps on the corrected app; a real start
  with it.
- 11:40-11:41, the owner's taps on the corrected app, dry-run flag
  set: Cancel cancelled after 1 s; leaving with Home cancelled after
  2 s; an uncancelled start went Asking, Preparing, Starting and ended
  "Not started: Dry run". The app's pictures of each state:
  `ipad-runs/20261206-launcher2/sheet-2.png`. Dry-run flag removed at
  11:42 for the real starts.

### 2026-12-06, 11:45-12:05: three starts with the native launcher, cable out: 3 of 3

Dry-run flag off. Each time: the owner restarted into iOS (starts 2 and
3), pulled the cable, tapped Launch Slate OS in Slate Launcher, pressed
Home when the screen was dark, and put the cable back at Android's home
screen, where the computer read the session's own log. Records:
`ipad-runs/20261206-launcher2/start-N-summary.txt` (kernel logs beside
them, private).

| start | Linux began (about) | store | splash to animation | boot completed after the kernel | kernel warnings | at the read |
|---|---|---|---|---|---|---|
| 1 | 11:45:58 | the iPad's flash | 19.8 s | 59 s | 0 | home screen in front, touch interrupts, internet answering |
| 2 | 11:54:00 | the iPad's flash | 19.0 s | 55 s | 0 | the same |
| 3 | 12:03:21 | the iPad's flash | 19.3 s | 60 s | 0 | the same |

- The kernel in all three: `#36`, the one installed at 09:32. The flash
  reader's block device read-only in all three.
- Not read yet: the iOS side of starts 2 and 3 (how long the launcher
  waited for iOS to settle after each restart). It is in iOS's own log
  and will be read when the iPad is next in iOS.
- The first launcher was not used and is still installed.

### 2026-12-06, 12:05-12:25: Alpha 0.2 staged for release, and built from a fresh clone of the staged copy

Nothing published. The public repository's clone (`/mnt/development/SlateOS`)
was not touched: `publication/prepare.sh` wrote the tree into
`publication/staging-alpha-0.2/`, and it was laid over a private clone
there (branch `alpha-0.2-staging`, pushing disabled): 40 files added, 19
changed against the public main.

- **Scan of every blob and commit** (`finalscan.py`): no kind of hit that
  Alpha 0.1's audit had not already looked at, and no new file among
  them. The tool had asked "the iOS device on the cable" for its
  identifiers, which today was the iPod; it now names the iPad by USB
  product and reads the other devices' identifiers from their saved
  files. **The iPad was in Slate OS, so its identifiers were not among
  the needles: to be repeated with the iPad in iOS.**
- **Build from a fresh clone of the staged copy**
  (`clonetest/verify-alpha02.sh`, results in `results-alpha02.txt`):
  `fetch-upstream.sh`, the UI's tests and build, the flash tools, the
  kernel source, root file system and the Android edition's boot bundle
  (4.5 minutes), and the launcher (built in the container with no
  network: **byte for byte the prebuilt one in the repository**) all
  exit 0.
- **Android and Mesa were built incrementally, not from nothing**: in
  the trees the Alpha 0.1 clone test had built from nothing on
  2026-12-04. Twelve patches were in already, the one new patch
  (libhardware 0002) applied, and the build took 4 minutes. The image:
  1396 files in `/system`, **1394 byte for byte those of the development
  image**; the other two are `build.prop` (build date) and `bin/adbd`,
  as on 2026-12-04. Mesa's notice is in it.
- **Image scan** of that image and its ramdisk (`image-scan.py`, with
  the private patterns): clean.
- Not run in the clone: `./cascadia k93 firmware` (Apple's firmware
  files), a boot of the clone's image.
- Documents for the release: INSTALL.md B.6, RECOVERY.md,
  IOS_MODIFICATIONS.md rows 18-28; the public README, roadmap and
  security document (the launcher's root helper acts on a request any
  app of the ordinary user could write; an untether widens the
  jailbreak's own exposure); draft notes
  `publication/release-notes-v0.2.0-alpha.md`.

### 2026-12-06, 12:51-13:00: the iOS side of the three starts; the scan with the iPad's identifiers

The tablet had stood at Android's home screen untouched for 47 minutes
(touch interrupt count unchanged since the read at 12:05), so it was
restarted into iOS over the cable (`slate-android stop; reboot`). iOS
answered 77 s later; "stay-in-ios: staying".

The helper's lines in iOS's log, and the app's own pictures of the third
start (`ipad-runs/20261206-launcher2/snaps3/`, `sheet-3.png`):

| start | iOS up since | the helper |
|---|---|---|
| 1 | 11:25 | "iOS calm after 9 s", handed over 11:44:15 |
| 2 | 11:50 | "iOS calm after 85 s", handed over 11:53:44 |
| 3 | 12:00 | **the owner tapped Cancel 2 s into the wait** ("cancelled after 2 s (cancel button)", the app shows "Cancelled. Nothing was started."), tapped Launch again; "iOS calm after 108 s", handed over 12:02:56 |

- So the wait after a restart, its counter and explanation, a real
  Cancel in a session that could have started, and a second request
  after it have all been seen on the iPad, not only in dry runs.
- Seen in the pictures and left as it is: the "iOS activity" line keeps
  the load from before the tap while a start is pending (the text under
  the status shows the current one).
- `debug-snapshot` and the app's 21 pictures removed from the iPad
  (explicit paths; copies on the computer).
- **The publication scan repeated with the iPad's identifiers** (18
  identifiers of the three devices among the patterns), on the staged
  copy with the documents of 12:25: the same kinds of hit in the same
  files as Alpha 0.1's audit; none of the iPad's, the iPhone's or the
  iPod's identifiers, no Wi-Fi name or key.

### 2026-12-06, 13:05-13:15: approved for publication as v0.2.0-alpha

The owner approved the publication as an experimental pre-release, with
the untether mention kept, the first launcher kept installed as a
fallback, credits, and the untested recovery procedures spelt out.

- `launcher-off` exercised before the documents relied on it (dry-run
  flag set for the test): a check answers "switched off", a start
  request is refused and logged; both flags removed again, and the
  launcher reports ready.
- ALPHA_0.2.md: no longer a draft; a summary, section 4 (recovery
  procedures never exercised: `kernel-restore`, the four remove
  commands, the full `dict-restore`, an iOS Update or Restore) and
  section 6 (credits). RECOVERY.md section 7 says the same.
- The first launcher stays on the iPad. No flash write, as before.

