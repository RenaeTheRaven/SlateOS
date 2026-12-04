# Hardware support — Slate OS, Android edition, iPad 2 Wi-Fi (K93AP)

Two columns matter and must not be confused:

- **Kernel**: what Cascadia's Linux drives on this board.  Taken from
  `devices/a5/docs/k93-bringup.md` (the Linux edition; verified there on
  hardware by that work, not re-verified here).  The Android edition uses
  the same kernel source and device tree plus `config/android.config`, so
  these drivers are present.  The Android-edition kernel booted on the
  iPad on 2026-12-03 (kDFU, from RAM; nothing written to NAND).
- **Android**: whether Android's userspace uses it.  *Verified* = seen on
  the iPad.  *Emulator* = the Android half seen under QEMU, where the
  device is a virtio stand-in.  *Built* = the HAL / configuration is in the
  image, never run.  *Not done* = nothing in the image for it.

**2026-12-03, on the iPad:** the Android edition boots to the launcher
(`sys.boot_completed=1` about 40 s after Android's init starts), from the
store over the USB cable.  What "Verified" rests on is said in each row:
"read back" means measured over ssh on the running iPad, "seen" means the
owner looked at the panel.  Evidence: `/mnt/development/SlateAndroid/ipad-runs/`.

| hardware | kernel (Linux edition) | Android side | Android status |
|---|---|---|---|
| CPU, 2x Cortex-A9, idle | works | ARMv7-A NEON, `cortex-a9` tuning; ART dex2oat for the same.  **No hardware integer divide** (`idiva`): SwiftShader assumed one and died with SIGILL until external/swiftshader patch 0001; the emulator's Cortex-A15 has it and hid this.  Anything else built with `-mcpu=cortex-a15`-like assumptions would fail the same way | Verified (boots, zygote and ART run) |
| RAM 468 MB usable (MemTotal 475,796 kB on the iPad) | -- | *iPad, first boot, idle at the launcher:* MemAvailable 235 MB; used PSS 197 MB + kernel 63 MB; zram (lz4, 320 MB) holding 35 MB in 10 MB.  Go 512 MB profile, zram 320 MB lz4 (`slate-android`), lmkd, `MALLOC_SVELTE`, `ro.config.low_ram`.  *Emulator*, same `mem=468M`, idle after first boot: MemAvailable 194 MB, used PSS 222 MB + kernel 98 MB, 40 MB swapped into 25 MB of zram (SurfaceFlinger 50, system_server 42, SystemUI 28, launcher 22 MB) | Verified (read back) |
| display 1024x768, simplefb | works | **iPad:** `hwcomposer.k93` composes on the CPU straight onto `/dev/graphics/fb0` (B G R x, 4096 bytes a line): 15-20 ms of SurfaceFlinger per frame, 0 when nothing changes; vsync 30 Hz from the composer's clock.  The framebuffer read back over ssh (`android/scripts/ipad-fbshot.sh`) shows the launcher, the list of applications, Settings and Recents with the right colours; the owner saw Android's first dialog on the panel.  Through SwiftShader and the framebuffer HAL of `gralloc.default` (what the emulator ran, and what `debug.slate.hwc=0` still gives) a frame cost 9.5 s of CPU.  160 dpi | Verified (read back; panel seen once) |
| GPU SGX543MP2 | **applications draw with it** on the iPad: Mesa 26.1.8 with the port's driver built for Android (`android/gpu`), OpenGL ES 2.0 / 1.1.  Ten of the driver's read-back tests pass as Android processes (`ipad-runs/20261203-gpu/native-tests-bionic.txt`).  Shattered Pixel Dungeon's title screen: 22 frames a second and 55% of the two cores, against 0.2 frames a second and 97% on SwiftShader; **28-29 frames a second since image 28**, where a thread copies each frame out while the next is drawn (30, its own limit, inside the game) | a window is rendered on the GPU and copied into its buffer at `eglSwapBuffers` (13 ms for the whole screen); the screen's composition stays on the CPU (`hwcomposer.k93`), and so does every window an application does not draw with GL itself.  Without the driver's data (the "pack", mounted from the store, not in the image) or with `persist.slate.app_egl=swiftshader` an application gets SwiftShader: both ways tried.  Missing: `EGLImage`s from gralloc buffers (`SurfaceTexture`), GLES 3, the GPU in SurfaceFlinger | **Verified on the iPad** for one game and the driver's tests; other GL applications untested |
| touch (Z2F13 on SPI) | works, after `z2-boot` loads the digitizer's firmware from stage 2 | *Emulator* (virtio multitouch, same evdev protocol B): taps, the keyboard and scrolling work.  evdev multitouch -> InputReader; `idc/Vendor_05ac_Product_0001.idc` marks it a touchscreen.  The driver registers as 05ac:0001 with `INPUT_PROP_DIRECT` (read from `apple-z2.c`), so the idc file's name matches and Android would take it for a touchscreen even without it.  The kernel already reports in the landscape screen's axes .  *iPad:* `z2-boot` ran, Android's input reader lists "S5L8940X Capacitive TouchScreen" as a multi-touch screen.  **2026-12-03: the owner used the launcher and Settings by touch** (472 interrupts counted afterwards) | Verified (the owner, by hand) |
| buttons: Home, Power, volume, side switch | work (gpio-keys) | `keylayout/gpio-keys.kl`: HOME, POWER, VOLUME_UP/DOWN.  On-screen navigation bar as well.  *iPad:* Android's input reader lists `gpio-keys` as a keyboard; **Volume Up: pressed by the owner, 2026-12-03** -- 12 edges counted on the key's GPIO line (`/proc/interrupts`, six presses), `KEYCODE_VOLUME_UP` delivered to the application in front, Android's media volume went up to 15 of 15.  **All of them, the owner's report of the same evening:** "All physical buttons work"; in that boot edges were counted on Home and Volume Up | Verified (the owner's test) |
| Wi-Fi BCM4329, SDIO, brcmfmac | works (WPA2-PSK, 2-3.5 MB/s) | *Emulator*, on a simulated mainline radio (mac80211_hwsim): HAL, wificond and supplicant start, the scan lists the access point, WPA2-PSK association and DHCP succeed from Settings by touch; Broadcom's private commands fail and nothing minds.  Needs kernel patch 0009 (wificond gets its capabilities by group).  brcmfmac itself under Android: not run.  AOSP's Wi-Fi HAL service with the `bcmdhd` legacy HAL over nl80211, `wificond`, `wpa_supplicant -Dnl80211`.  The legacy HAL's vendor commands are Broadcom-Android's and brcmfmac does not answer them: expected to cost statistics and scan offload, not association -- **expected, not seen**.  **iPad, 2026-12-03:** the owner joined the home network (WPA2) from Settings; Android has an address on `wlan0`, its own routing table for it, pings by address and by name, and marks the network VALIDATED; it reconnects by itself after Android restarts.  As expected the Broadcom-only statistics are missing: RSSI reads -127 and link speed -1, so the status bar shows Wi-Fi without signal bars.  Throughput not measured.  **iPad, night of 2026-12-03/04:** 7 h 14 min idle soak with 14 Wi-Fi off/on cycles and 29 Wi-Fi Direct searches: no kernel oops, no restart, reconnected every time, 2099 of 2100 pings outside the minute after each off/on (ANDROID_DEVELOPMENT.md).  Hours under load, a weak signal and the no-cable case are not covered | Verified (the owner joined; connectivity read back; one night's idle soak) |
| Bluetooth BCM4329 on UART3 | works (`bluetooth on`, patchram) | `BOARD_HAVE_BLUETOOTH := false`; no HCI HAL | Not done |
| audio CS42L63, speaker + headphones | works (ALSA card `iPad2`) | `audio.primary.k93` (`android/device/slate/k93/audio/`): tinyalsa playback HAL, finds the card by its ALSA id, 48 kHz stereo; if the card is missing it discards audio in real time instead of failing.  No capture, no mixer routing (the kernel's defaults are trusted), never heard.  *iPad:* the card `iPad2` is there and audioflinger's output thread is open on the HAL; no sound played yet.  **iPad, 2026-12-03:** three notes through AudioTrack -> AudioFlinger -> the HAL (48 kHz stereo, the PCM running, frames counted) and through `tinyplay`; **the owner heard them from the speaker**.  Headphones, volume keys and recording: not tried.  **Media volume:** AOSP's default (5 of 15) is -33 dB here, at which a film is silent while system sounds (-11 dB) are heard -- what the owner met as "no audio in video"; the build now starts at 11 of 15 (`ro.config.media_vol_default`), and the film was heard once the volume was raised.  No underrun in 30 s of YouTube at 240p-480p; at 720p60 the decoder starves the audio track  **Loudness, 2026-12-03:** the owner found full volume very quiet.  The codec's master volume (the Linux edition's volume control) was still at its boot value, 48 of 62 = -14 dB, under Android's own software volume.  `slate-android` now sets it to 62 (0 dB, iOS's full scale) at each start; changed while a film played, and the owner confirmed it ("audio is good") | Verified (speaker, heard by the owner; film sound too) |
| video decoder (`vxd`), encoder (`vxe`), `scaler0/1`, `jpeg` | **no driver** (the nodes are in Apple's device tree with their IOMMU `dart-nrt`; nothing in the kernel uses them) | Android's software codecs: `OMX.google.h264.decoder` and the others, in `media.codec`.  `gralloc.default` hands out YV12 buffers and `hwcomposer.k93` converts and scales them (NEON), so decoded video is not drawn with GL.  **iPad:** 30 frames a second at 240p / 360p / 480p H.264 (local files and YouTube), VP9 360p (local file); 720p60 about 9.  A driver for the decoder would mean reverse-engineering iOS's (an Imagination VXD core, its firmware, the IOMMU and clocks) and an OMX component over it: not started, not small | Verified in software (measured, seen and heard by the owner)  **2026-12-04, measured again with frame timing** (`videobench.sh`): local H.264 480p 30.1 frames a second and on time; 720p30 15.1 (49% of frames not shown, 42 ms late on average); 1080p30 0.2; no audio underrun in any.  The hardware decoder was investigated and not attempted: VIDEO_ACCELERATION.md |
| backlight (PMU WLED) | works | `lights.k93` + `android.hardware.light@2.0`: the brightness slider writes `/sys/class/backlight/apple-pmu-wled/brightness`, with a 3% floor so the screen cannot be made black.  *iPad:* the setting's 102/255 arrived as 818/2047 in sysfs | Verified (read back; the slider not yet moved by hand) |
| battery bq27540, charging | works | Android's healthd reads `/sys/class/power_supply` generically; *iPad:* `dumpsys battery`: level 100, USB powered, 4160 mV, 26.7 C -- the gauge's values.  Cable out (2026-12-04, from the flash): NewPipe at 480p 708 mA (2.9 W, about 9 h from a full 6611 mAh), screen on and idle 466 mA (about 14 h), asleep 410 mA (about 16 h); 100% to 97% in 30 minutes, 30.5-31.7 C.  Cable back in, a computer's port: Charging, +509 to +528 mA | Verified on the tablet (discharge measured over 30 minutes; a full discharge and a full charge not run) |
| accelerometer, gyro, compass, light | work (IIO) | no sensors HAL; auto-rotation is off in the overlay | Not done |
| cameras (H4 ISP, V4L2) | work | camera service disabled (`config.disable_cameraservice`) | Not done |
| USB gadget | works (CDC ECM + ACM): the development link | stays with the outer Linux (ssh, the store: NBD and NFS).  adb is over TCP 5555 on that link, not USB adb, and a firewall rule (`slate-adb-fence.sh`) refuses it on every other interface, Wi-Fi included (*Emulator*: refused on an unlisted interface, answered on the listed one) | Built |
| USB host | untested (needs a 30-pin adapter) | -- | Not done |
| NAND (PPN, 16 GiB) | **Android's system and data seed are read from it at every standalone start** (`k93nand`, started by the launcher; 6 s to map, 8.9 MB/s). Still read-only, from user space: iOS's System partition as a block device, mounted as HFS+ under Linux, 9 MB/s; 509 MiB verified against Apple's signed hashes (`android/nand/k93nand`, started by hand).  Not used by Android yet.  No writing, no kernel driver on this board | STORAGE_ARCHITECTURE.md section 9 | **iPad, read-only** |
| suspend | not used | the kernel has no suspend-to-RAM.  Android's sleep works as far as it can: *iPad:* a sleep event puts the backlight at 0 and the composer draws no frames; a wake event restores both (2026-12-03, events injected over adb).  **With the Power button, cable out (2026-12-04):** dark on Power, 15 minutes asleep, back on Power, touch works, Wi-Fi answers, no new bus fault or crash | Verified (screen off and on, by the owner with the key); little power saved: 410 mA asleep against 466 mA awake and idle |
| RTC / time | NTP in the Linux edition | Android's own NTP once Wi-Fi is up | Built |

## Emulator stand-ins (QEMU `virt`)

| | |
|---|---|
| display | virtio-gpu through DRM's fbdev emulation, 1024x768 XRGB8888 |
| touch | virtio multitouch, driven by `adb shell input` |
| network | virtio-net (eth0), managed by Android's EthernetService.  8.1's Ethernet never declares itself unmetered, so store clients ask before each download; Wi-Fi declares it, so this should not be seen on the iPad (not verified).  With `NET=wifi` the wired link is the outer Linux's alone and Android has a simulated radio (mac80211_hwsim) and an access point to join (`android/qemu/wifi-ap.sh`) |
| storage | three virtio disks: system.sfs, data.img, ramdisk.img |
| CPU | emulated Cortex-A15 x2 (TCG): slower than the host, unrelated to the A5's real speed.  Timings from the emulator are not performance measurements |

## Known kernel differences from an Android kernel

- No `xt_qtaguid` / `xt_quota2`: per-application data accounting and data
  limits do not work.  Framework patch 0002 keeps
  system_server from waiting 30 s for the missing module at boot.
- No `sdcardfs`: 8.1's FUSE `sdcard` daemon serves `/sdcard` (emulator:
  mounted, read and written).
- No wakelocks / suspend (see above).
- Binder speaks only the 64-bit protocol (mainline since 6.2): the image is
  built with `TARGET_USES_64_BIT_BINDER`.  Prebuilt 32-bit-binder vendor
  blobs would not work; there are none.
- ashmem is a port of the v5.17 driver (`devices/a5/patches/files/drivers/android/`).
- SELinux is **permissive** (see ANDROID_DEVELOPMENT.md 1.3 and 1.7).
- Android's network permissions (INTERNET as group inet, CAP_NET_RAW /
  CAP_NET_ADMIN by group) are a port of Android's kernel patch
  (`devices/a5/patches/tree/0009`).
- Private (adoptable) volumes: device-mapper + dm-crypt are built in and
  `loop.max_part=7` is on the command line (STORAGE_ARCHITECTURE.md 7).
