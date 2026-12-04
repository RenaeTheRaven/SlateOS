# Slate OS, Android edition: Alpha 0.1

2026-12-04.  Android 8.1 (Go) on the iPad 2 Wi-Fi (iPad2,1, K93AP) with
iOS 9.3.5, started from iOS and leaving iOS in place.  One iPad was used
for everything below.

Milestone `ipad-alpha-0.1-20261204` (git tag `milestone/ipad-alpha-0.1-20261204`):
the system image, the ramdisk, the boot bundle, the files installed on the
iPad, and the commit they were built from
(`android/scripts/milestone.sh list|restore`).

## What this release is

| | |
|---|---|
| system image | AOSP 8.1.0_r81, `slate_k93-userdebug`, build 31; SquashFS with 64 KiB blocks, 192 MiB |
| kernel | Project Cascadia's Linux for the A5 with the Android edition's changes; boot bundle `e1a6220c...` |
| where it starts from | the iPad's own flash, from files iOS put there (`/slate`, 220 MiB on System), or a computer's store over the cable |
| what it needs at every start | iOS, the Carbon jailbreak applied by hand, then Home once |

## Verified on the iPad for this release (2026-12-04)

| | result |
|---|---|
| start with the cable out | the hand-over ran by itself after the jailbreak, the store was the flash ("no computer on the cable"), Android's boot completed 55 s after the kernel, 85 MiB read; no crash; Wi-Fi up; the owner played NewPipe.  Six hand-overs by the daemon since it was installed, each of which started |
| image integrity | the three image files read back through the flash reader are byte for byte the build's (SHA-256) |
| NewPipe from the flash | 360p 30.0-30.3 frames a second, 480p 29.9-30.1, no audio underrun (measured); 720p60 about 12 frames a second (the owner's estimate) -- not usable, as expected of software decoding |
| application switching | 74-76 s for the test round, against 128-142 s with the previous image |
| Wi-Fi start | the bus fault is detected and repaired; injected for good, the chip is restarted and comes back; eight restarts in a row clean |
| battery, cable out | 480p video 708 mA (about 9 h from full), idle 466 mA (14 h), asleep 410 mA (16 h) |
| sleep and wake | Power: dark; Power: back, touch and Wi-Fi working, after 15 minutes asleep |
| charging | from a computer's port, about 0.5 A |
| filesystem recovery | verified on 2026-12-03 (the store cut under load: 53 of 53 promised files whole); not repeated today |

## Not in this release, and why

- **Nothing Android writes survives a start from the flash.**  Android's
  data is in memory over a read-only seed.  A driver that writes the
  iPad's flash does not exist: [STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md)
  has the requirements, the research so far, the hardware's limits and
  what is unsolved, so that the work can resume when a supported way
  appears.  With the computer's store on the cable, data does persist.
- **No start without the tap in iOS**: needs an untethered jailbreak; on
  hold ([STANDALONE_INSTALL_PROPOSAL.md](STANDALONE_INSTALL_PROPOSAL.md) section 8).
- **No hardware video decoding**: the decoder is identified, has no
  driver and no usable firmware ([VIDEO_ACCELERATION.md](VIDEO_ACCELERATION.md)).
- **No suspend**: sleep saves about a tenth of the idle power.
- Bluetooth, cameras, sensors, rotation: not in Android yet
  ([HARDWARE_SUPPORT.md](HARDWARE_SUPPORT.md)).
- Security: December 2017 patch level, SELinux permissive, no verified
  boot.  Not for accounts or data that matter.

## Not verified

- A full battery discharge, a full charge, a wall charger.
- More than one start with the cable out on *this* image (the five before
  it were on yesterday's).
- Any other iPad.
- A build with Apple's firmware step (`./cascadia k93 firmware`) from a
  fresh clone; see BUILD_INSTRUCTIONS.md.

## Documents

| | |
|---|---|
| [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md) | building everything |
| [INSTALL.md](INSTALL.md) | on the cable, and installed to start on its own |
| [RECOVERY.md](RECOVERY.md) | the way back from every step |
| [IOS_MODIFICATIONS.md](IOS_MODIFICATIONS.md) | every change made to iOS on the test iPad |
| [HARDWARE_SUPPORT.md](HARDWARE_SUPPORT.md), [APP_COMPATIBILITY.md](APP_COMPATIBILITY.md) | what works |
| [ANDROID_DEVELOPMENT.md](ANDROID_DEVELOPMENT.md) | the log, with dates |
