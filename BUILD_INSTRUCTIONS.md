# Building and booting Slate OS, Android edition

## From a clone of the published repository

This sequence was run on 2026-12-04 from a fresh clone of the GitHub
repository, on the developer's computer, with an empty AOSP tree and an
empty compiler cache (ALPHA_0.1.md has what came out).  The scripts'
default locations are the developer's (`/mnt/development/SlateAndroid`);
the variables below move them.  About 110 GB of disk.

```bash
./fetch-upstream.sh                 # Project Cascadia at the pinned commit
./cascadia k93 doctor               # says what the host lacks (docker, git, python3, rsync)
./cascadia k93 firmware             # Cascadia's step: the firmware files from your own IPSW.
                                    # NOT run in the verification; without it the bundle
                                    # builds, and has no Wi-Fi, touch or GPU firmware in it
./cascadia k93 kernel
./cascadia k93 rootfs
export SLATE=$HOME/slate-build      # any directory with the room
android/nand/build.sh $SLATE/nand-tools
CASCADIA_EDITION=android K93NAND_DIR=$SLATE/nand-tools ./cascadia k93 build
OUT=$SLATE android/gpu/build.sh     # the GPU driver; before the Android build
export AOSP=$SLATE/aosp
android/scripts/build.sh image      # the build container
android/scripts/build.sh sync       # AOSP 8.1.0_r81, about 40 GB
android/scripts/build.sh build      # 41 minutes here, with an empty cache
```

Then the store (`STORE=$SLATE/store AOSP=$SLATE/aosp android/scripts/store.sh ...`,
section 3) and the iPad (sections 4 on, and INSTALL.md; `ART=$SLATE` for
`ios-standalone.sh`).  **Not verified from a clone:** the firmware step,
the GPU driver's data pack (section 1), and everything that needs the iPad:
those were done from the developer's tree.

The rest of this document is the developer's own arrangement: a second
checkout beside Project Cascadia's, borrowing its downloads.  Skip
section 0 in a single clone.

---

Everything runs from the worktree `/mnt/development/Project-Cascadia-android`
(branch `android-experimental`).  Docker is the only host requirement beyond
the Linux edition's (`./cascadia k93 doctor`); no sudo is used anywhere.  If
your login session predates your membership of the `docker` group, prefix a
command with `sg docker -c "..."` (the scripts under `android/` do it
themselves).

Disk: about 39 GB of AOSP source, 60+ GB of build output, a 30 GB ccache.

## 0. Once per machine

```bash
# the worktree shares nothing ignored with the main checkout; give it the
# pieces the boot tooling expects
mkdir -p build && ln -sfn /mnt/development/Project-Cascadia/build/pylib build/pylib
ln -s /mnt/development/Project-Cascadia/devices/a5/iPad2,1_8.4.1_12H321_Restore.ipsw devices/a5/
# its own kernel tree and firmware (copied, so the Linux edition's build is untouched)
for d in linux cross k93 initramfs-root alpine-rootfs overlay cache apk-unpack out known_hosts; do
    cp -a /mnt/development/Project-Cascadia/devices/a5/build/$d devices/a5/build/
done
```

## 1. Android (AOSP 8.1)

```bash
android/scripts/build.sh sync      # android-8.1.0_r81, shallow: ~39 GB, ~10 min at 18 MB/s
android/scripts/build.sh image     # the build container (Ubuntu 18.04, OpenJDK 8)
android/scripts/build.sh build     # device tree + patches into the tree, then make
                                   # JOBS=7 DETACH=1 ... runs it as the container
                                   # slate-aosp-build: docker logs -f / docker wait
```

Output: `/mnt/development/SlateAndroid/aosp/out/target/product/k93/`
(`system.img` is the SquashFS, `ramdisk.img` Android's root).

**The GPU driver** is built before the image, once, and again when
`android/gpu` or `devices/a5/mesa` change:

```bash
android/gpu/build.sh               # Mesa + the SGX driver for Android: ~10 min
```

`build.sh build` puts its output into the image if it is there, and builds
an image with software GL only if it is not.  The driver's data (the
"pack") is not in the image: copy `devices/a5/build/sgx2d/pack` (from
`./cascadia a5 dev gpu`) to `<store>/gpu/sgx2d/`.  See
`android/gpu/README.md`.

Things that went wrong and are fixed in the tree:

- **Jack server "SSL error"**: Android 8.1 compiles Java with Jack, whose
  client and server speak TLS 1.0/1.1 on localhost; OpenJDK 8u300+ disables
  both.  `android/docker/Dockerfile` removes them from
  `jdk.tls.disabledAlgorithms`.
- **`lz4` package**: it is `liblz4-tool` on Ubuntu 18.04.
- **dex2oat aborts with "ANDROID_DATA not set and /data does not exist"**
  at 99% (every `package.odex`).  The message hides the cause: "Failed to
  mmap at expected address" for `boot-framework.art`.  On a recent host
  kernel (seen on 7.0, ext4) a file mapping of 2 MB or more is moved to a
  huge-page boundary even when an address is asked for, and 2017's ART asks
  with a hint, not `MAP_FIXED`.  `android/patches/art/0001-*` makes the
  host build of ART ask with `MAP_FIXED_NOREPLACE`.  The container's kernel
  is the host's, so an older Ubuntu image does not avoid it.

## 2. The kernel and the boot bundle

```bash
CASCADIA_EDITION=android ./cascadia k93 build
#   SLATE_ANDROID_AUTOSTART=0 ...   leave Android to `slate-android start` over ssh
```

The Linux edition's build with four differences: `config/android.config`
merged in (binder, ashmem, SELinux, cgroups, netfilter, zram, SquashFS lz4,
FUSE, Android's network permissions, device-mapper + dm-crypt), two kernel
patches of Android's own (`patches/tree/0008` ashmem, `0009` paranoid
network), Android's boot arguments in the device tree
(`androidboot.hardware=k93 androidboot.selinux=permissive
slate.edition=android loop.max_part=7 apple_sgx.idle_off_ms=3000
apple_sgx.clock_mode=2 apple_pmu_wled.standby=1`: the last three are
power saving, POWER_MANAGEMENT.md sections 7 and 8), and `android/target/slate-android`
in the image in place of the LVGL shell.  Output:
`devices/a5/output/staging-bundle.bin`.

Since Alpha 0.2 the bundle also carries **the boot splash**
(`android/splash/`, [its README](android/splash/README.md)): the bundle
build makes it with `android/splash/build.sh` (python3 with PIL for the
texts, the port's container for the compiler).  `SLATE_SPLASH=off` builds
a bundle without it; `SLATE_SPLASH_DIR=` takes one already built.  The
splash is only seamless with an Android image from the same source: the
image's `hwcomposer.k93` and `gralloc` leave the splash on the panel until
Android has a picture (section 1's build; `android/patches/hardware/libhardware/0002-*`).

Two more things belong to the Android edition's bundle since 2026-12-04:

- **The tools for the tablet's own flash**, built once and picked up by
  the bundle build when `K93NAND_DIR` names their directory:

  ```bash
  android/nand/build.sh        # k93nand, k93recover, k93scan, slate-loop (static ARM) into
                               # /mnt/development/SlateAndroid/nand-tools
  K93NAND_DIR=/mnt/development/SlateAndroid/nand-tools CASCADIA_EDITION=android ./cascadia k93 build
  ```
  `slate-loop` mounts an image *file* through a loop device with direct
  I/O, so the compressed image is not held in memory beside the pages
  decompressed from it; without it the launcher falls back to
  `mount -o loop` and says so.
- **A quiet kernel console** (`quiet loglevel=3`): the serial console
  costs 10-20 ms a line and nobody reads it on a tablet.
  `SLATE_ANDROID_CONSOLE=verbose` in the build's environment keeps the
  port's `loglevel=8 ignore_loglevel` for debugging over the UART.

`./cascadia` calls docker directly: in a login session older than your
docker group membership, put the command in a script and run
`sg docker -c /path/to/script` (sg takes one word; quoting a pipeline
through it goes wrong).

## 3. The store (on this computer)

```bash
android/scripts/store.sh images     # system.sfs + ramdisk.img from the AOSP build
android/scripts/store.sh data 3     # a new 3 GB data.img (refuses to replace one)
android/scripts/store.sh up         # the server (docker container slate-store)
```

The container waits for the cable's address (it exists only while the
tablet runs Linux), so it can be started before the tablet is.

`/mnt/development/SlateAndroid/store`, served to 10.55.0.2 only on
10.55.0.1: the two images as network block devices (nbd-server, port
12050), the other files over NFS (unfs3, port 12049).  After a change to
`android/store-server`, `store.sh up` again -- with Android stopped.  The container restarts by itself; `store.sh down` removes it.

## 4. Booting the iPad

The iPad must be in its **jailbroken** iOS, on the cable.  This iPad's
jailbreak (Carbon) is semi-untethered: after every reboot, including the
one Linux's `reboot` does, **open Carbon on the iPad and tap Jailbreak**
first.  Then:

```bash
./cascadia k93 flash --kdfu --no-link --no-uart
#   when the iPad's screen goes dark, press Home once
```

Or, all of it in one step -- the store up, the flash, waiting for the
iPad's Linux and then for Android, a screenshot and the first measurements
into `/mnt/development/SlateAndroid/ipad-runs/<time>/`:

```bash
android/scripts/ipad-boot.sh
#   when the iPad's screen goes dark, press Home once
```

`--no-link`: this computer's end of the cable (10.55.0.1) is a
NetworkManager profile (`cascadia-usb`) that comes up by itself; the flash
script's own way needs sudo.

Then, on the iPad's Linux (`ssh -i ~/.ssh/cascadia root@10.55.0.2`):

```sh
slate-android start      # unless the bundle autostarts it
slate-android status
slate-android logcat
slate-android shell
slate-android stop
```

and from the computer: `adb connect 10.55.0.2:5555`.

Back to iOS: `reboot` on the iPad's Linux (30-140 s).  Back to the Linux
edition: Carbon again, then `./cascadia k93 flash --kdfu` **from the main
checkout** (`/mnt/development/Project-Cascadia`), whose bundle is untouched.

After **removing** something from the image (a package, a library), the
build's output directory still holds it: `android/scripts/build.sh make
installclean` before `build.sh build`.

### A new system image on a running iPad

No reboot of the iPad is needed for a new `system.sfs`, only of Android:

```
android/scripts/build.sh build || exit      # a failed build must stop here
ssh -i ~/.ssh/cascadia root@10.55.0.2 /usr/local/bin/slate-android stop
android/scripts/store.sh images             # never while Android has system.sfs mounted
ssh -i ~/.ssh/cascadia root@10.55.0.2 '(setsid nohup /usr/local/bin/slate-android start >/tmp/slate-android.log 2>&1 </dev/null &)'
```

About 40 s later `getprop sys.boot_completed` is 1.

### Recovery milestones

`android/scripts/milestone.sh save NAME` keeps the store's `system.sfs`
and `ramdisk.img`, the boot bundle and the commit (tag `milestone/NAME`)
in `/mnt/development/SlateAndroid/milestones/NAME`; `restore NAME` puts
them back (stop Android on the iPad first, start it after); `list`.
`data.img` is not part of a milestone.

| milestone | what worked on the iPad |
|---|---|
| `ipad-usable-20261203` | boots to the launcher in 40 s; touch, launcher, Settings, Recents; Wi-Fi joined from Settings by the owner; CPU composer at 30 Hz.  "Slightly sluggish but usable" (the owner).  **Its launcher dies as soon as a third-party application is installed** (ANDROID_DEVELOPMENT.md, log): use the next one |
| `ipad-apps-20261203` | the same with the launcher fixed; sound heard; F-Droid, a music player and a notes application installed and started |
| `ipad-video-20261203` | partial redraws; YV12 buffers and video in the composer; local 360p/480p clips at 30 frames a second |
| `ipad-youtube-20261203` | the same with the composer's two savings for video and media volume starting at 11 of 15; YouTube in NewPipe at 240p-480p, 30 frames a second with sound |
| `ipad-gpu-20261203` | the same, and applications that use OpenGL ES draw on the GPU (a game at 22 frames a second that had 0.2); SwiftShader when the pack is not mounted |
| `ipad-nbd-20261203` | image 27 and the first bundle whose launcher takes the store's images as network block devices (`/data` no longer loses writes); YouTube at 360p re-measured on it |
| `ipad-live480-20261203` | image 29 with the bundle that has the master-volume line (booted by the owner): the software decoders declared at what they can do, so live streams settle at 480p and play at 30 frames a second |
| `ipad-gpu-thread-20261203` | image 28 with that bundle: the GPU's frames copied out by a thread, the game at 28 frames a second; YouTube as before.  The bundle's launcher lacks the master-volume line (see the log) |

### Looking at the screen, and at the composer

- `android/scripts/ipad-fbshot.sh out.png`: the framebuffer, i.e. the
  panel.  `screencap` works but renders the screen again with GL (10 s).
- `dumpsys SurfaceFlinger | grep -A2 '^hwcomposer.k93'`: frames composed,
  mean and last compose/present times, frames that needed GL.
- `setprop debug.slate.hwc.fps 60; stop; start` (inside Android): another
  vsync rate until Android's init is restarted.  `debug.slate.hwc 0` the
  same way: no composer, SwiftShader composes (9.5 s a frame; for
  comparison only).
- `simpleperf record -p $(pidof surfaceflinger) ...` is in the image
  (`/system/xbin`), and the kernel has perf events.

## 4a. The tablet on its own

INSTALL.md section B is the procedure in order; RECOVERY.md the way back.
The commands:

```bash
android/scripts/standalone.sh seed-image    # a working copy of data.img to make the seed from
android/scripts/standalone.sh seed          # data-seed.sfs: what /data starts from on every boot
android/scripts/standalone.sh pack          # $STORE/standalone: zstd system image (32 KiB blocks), ramdisk, GPU data
android/scripts/ios-standalone.sh probe     # iOS jailbroken, on the cable: read-only
android/scripts/ios-standalone.sh loader-test
android/scripts/ios-standalone.sh dict-backup && ... dict-rehearse && ... dict-remove
devices/a5/tools/k93-pcless.sh build        # kernelcache, ramdisk, devicetree, iBEC from the bundle
android/scripts/ios-standalone.sh store-install && ... boot-install
android/scripts/ios-standalone.sh start     # screen dark: press Home once
```

Each of these says what it will change; `IOS_MODIFICATIONS.md` lists what
was changed on the owner's iPad and how to undo it.  After kloader the iPad
is asleep and off USB until Home is pressed (left alone it woke after 13
minutes).  `status`, `store-remove`, `boot-remove` and `dict-restore` are
the way back.

## 5. Without the iPad: the emulator

```bash
android/qemu/run.sh kernel          # mainline 6.12 + ashmem + config/android.config, for QEMU "virt"
android/qemu/run.sh start           # same system.sfs, ramdisk.img, initramfs and launcher
android/qemu/run.sh ssh             # the outer Linux
android/qemu/run.sh adb shell       # Android
android/qemu/run.sh shot /tmp/s.png # the screen
android/qemu/run.sh stop
```

What it shows is Android's userspace on this kernel and the launcher's
logic.  It says nothing about the iPad's display, touch, Wi-Fi or audio
drivers, or about speed on a Cortex-A9.

More than one, and Wi-Fi:

```bash
INSTANCE=1 android/qemu/run.sh start         # a second machine: its own data.img
                                             # (qemu-1/), ssh 2223, adb 5558
NET=wifi android/qemu/run.sh start           # the wired interface belongs to the
                                             # outer Linux alone (as usb0 does on
                                             # the iPad); Android gets wlan0, a
                                             # simulated radio (mac80211_hwsim)
android/qemu/run.sh ssh 'sh -s' < android/qemu/wifi-ap.sh
                                             # an access point on the second
                                             # simulated radio: "SlateTest",
                                             # WPA2 "slate-test-1234", DHCP
```

Without `NET=wifi` Android manages the wired interface itself and will not
connect to Wi-Fi at all: Ethernet outranks it, as on any Android.

Driving it: `adb shell input tap X Y` and `run.sh shot` for the picture.
Three habits that cost time until learned:

- `adb shell input text` loses characters here; tap the on-screen keyboard.
- Do not poll `adb connect` in a loop while Android boots: adbd can be left
  with half-closed connections and stay "offline".  Wait with
  `run.sh ssh '/usr/local/bin/slate-android shell getprop sys.boot_completed'`;
  if adb is already stuck, `setprop ctl.restart adbd` the same way and
  `adb kill-server`.
- `android/scripts/store.sh images` replaces the `system.sfs` a running
  emulator has mounted.  Stop the emulators first.

The cloud volume (STORAGE_ARCHITECTURE.md 8), against a test server that
listens on this computer's loopback only:

```bash
mkdir -p /mnt/development/SlateAndroid/cloud-test
truncate -s 1G /mnt/development/SlateAndroid/cloud-test/cloud.img
NAME=slate-store-test BIND=127.0.0.1 PORT=12050 CLIENTS=127.0.0.1 \
    STORE=/mnt/development/SlateAndroid/cloud-test android/scripts/store.sh up
android/qemu/run.sh ssh '/usr/local/bin/slate-cloud attach'    # then: adopt, once
android/qemu/run.sh ssh '/usr/local/bin/slate-cloud watch' &
docker stop slate-store-test; docker start slate-store-test    # pull it, put it back
```

## 6. Applications

```bash
android/apps/fdroid-fetch.py --dest /mnt/development/SlateAndroid/apks PACKAGE...
                                             # newest release for ARMv7 + Android 8.1
                                             # from f-droid.org's signed index;
                                             # certificate and SHA-256 checked
SERIAL=127.0.0.1:5556 TARGET=emulator android/apps/apptest.sh APK [SECONDS]
                                             # install, start, wait, screenshot, PSS,
                                             # crash count -> apptest/results.tsv
                                             # (the iPad: SERIAL=10.55.0.2:5555 TARGET=ipad)
android/apps/matrix.py                       # the table in APP_COMPATIBILITY.md, from
                                             # results.tsv and android/apps/notes.tsv
```
