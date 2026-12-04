# Standalone installation — proposal

Slate OS, Android edition, iPad 2 Wi-Fi (K93AP).  Written 2026-12-03.

Every step that writes to the iPad's flash, changes a partition, or changes
what iOS boots is marked **APPROVAL**, and waits for the owner's explicit
yes for that step.  The steps without that mark only read, or only touch
files on the computer.

**Status, 2026-12-03 evening.**  The owner approved: stage 1's boot files
(after the loader was verified), and for stage 2c-ro the removal of
unneeded keyboard dictionaries (backed up first, recovery verified, iOS
kept working).  The untethered jailbreak is to be investigated only.  Not
approved: erasing iOS, raw NAND writes (all of stage 2c).

| step | state |
|---|---|
| loader test on this iOS (kloader + patched iBEC, no file on System) | **passed**: Recovery, then `reboot` back to iOS |
| backup of the dictionaries | done: 341 files, 430 MiB, on the computer |
| 48 dictionaries removed (the set restorable at once), store and boot files on System | **done**, each file verified on the iPad; `en`, `zh`, `zh-Hans`, `zh-Hant`, `ko`, `tr` kept at the owner's word |
| Linux started from iOS, kernel loaded from System by the iBEC | **works** (cable attached) |
| Android with its system read from the flash, `/data` in memory | **works**: `boot_completed` in 95 s empty, 63 s over the seed (cable attached to observe) |
| the same with no cable at all | **works** (the owner, 21:38): Android's init 14 s after the kernel, launcher, Wi-Fi from the seed |
| applications' data on the in-memory `/data` | was deleted by Android at every start (no SELinux labelling on overlayfs); **fixed** by one policy rule, verified at a cold start from the flash |
| Wi-Fi driver crash that reset the tablet | patched (`patches/tree/0010`); in the installed kernel; needs hours of running to call fixed |
| persistent `/data` on the tablet | **not there**: needs a flash writer; not approved, not written |
| automatic hand-over (launch daemon, `android/ios`) | **installed 2026-12-03 with the owner's word**; guards 4 of 4; started by Carbon's jailbreak alone it has handed over **five times in a row** (2026-12-03 23:43; 2026-12-04 07:18, 07:34, 08:02 and 08:2x) since the wait for iOS to settle went in, after three failures that each changed the daemon. **The fifth was with the cable unplugged**: Android from the flash store, verified from the tablet's own kernel log |
| untether (iocaste) | static check only: the binary's device table names iPad2,1; not installed |

What was changed on iOS, step by step, with the way back:
`IOS_MODIFICATIONS.md`.

Background and the routes considered: `STORAGE_ARCHITECTURE.md` sections
1, 4 and 6.  This document turns them into a plan with gates.

## 1. Where the tablet is today

| | today | what "standalone" needs |
|---|---|---|
| starting | the computer sends the kernel over USB (kDFU), after the owner has opened Carbon on iOS and tapped Jailbreak | a start from the iPad's own glass |
| Android's system (258 MB SquashFS) | an image on the computer, a network block device on the USB cable | on the iPad, or on something that travels with it |
| applications and user data (`data.img`, ext4, 3 GB) | the same | the same, writable |
| the GPU driver's data (9 MB) | the same | the same, read-only |
| Wi-Fi | Android's own, rejoins the saved network by itself after every start (seen at each of today's restarts) | nothing more |
| power | charges and reports the battery; no suspend in the kernel; the power key is not handled | see section 6 |

Facts about this iPad that decide the plan (`ios-probe.txt`, 2026-12-02,
read-only):

- iOS **9.3.5** (13G36), jailbroken with Carbon: **semi-untethered** --
  after every iOS reboot the jailbreak has to be re-applied by hand before
  anything unsigned can start.
- Two partitions only: System 2.0 GB with **105 MB free**, Data 13 GB with
  13 GB free.  Data is encrypted file by file; Linux cannot read it.
- **The NAND is PPN** (asked of the chips themselves from Linux,
  2026-12-03: `STORAGE_ARCHITECTURE.md` section 9): 16 GiB in 8 KiB pages,
  a different geometry from the iPad mini's, and iOS 9.3.5 lays its data
  out differently from the iOS 8.4.1 the port's NAND writer was proved
  on.  Linux has read iOS's partition table and System's volume header
  from it: System has 125 MiB free.

## 2. What cannot be had

- **A cold start with no touch at all.**  The boot ROM and iBoot only start
  Apple-signed code.  Every route to Linux goes through a running,
  jailbroken iOS (kloader), or through a computer or microcontroller on
  the dock connector (kDFU, checkm8).  With Carbon that means: power on,
  iOS boots, open Carbon, tap Jailbreak, then start Android -- about a
  minute of the owner's attention, no computer.  An untethered jailbreak
  does not exist for 9.3.5 on this device; one exists for older iOS
  versions, which is part of route C below.
- **Android on iOS's Data partition as files.**  It has the room, and iOS
  could put the files there without Linux writing anything, but they would
  be encrypted with keys that live in the A5's hardware.
- **Android in RAM.**  468 MB cannot hold the system and run it.

## 2a. "Completely replace iOS": what that can mean on this iPad

The owner's stated goal (2026-12-03).  Said plainly, from what is known
today:

- **Nothing but Apple-signed code starts from a cold power-on.**  The boot
  ROM checks the first loader, which checks iBoot, which checks the
  kernel.  The one public way round the boot ROM on this chip (checkm8)
  works only with the iPad in DFU mode and something on the dock connector
  driving it, at every start; it leaves nothing behind.  No public
  untethered loader-level exploit for this iPad's current iOS is known to
  this project.  So there is no known way to have the iPad power on
  straight into Slate OS with iOS erased.
- **What can be had instead: iOS as the boot loader.**  iOS stays, as
  small as it can be made, and hands over to Slate OS by itself: the
  port's "start from iOS" files on System (33 MB), and something that
  runs them at boot.  With Carbon that something is the owner (open
  Carbon, tap, run `linux`); with an untethered jailbreak it can be a
  launch daemon, with a held button as the way to stay in iOS.  The
  port's notes name such a jailbreak for 9.3.5 (EverPwnage with its
  untether); it has not been tried on this iPad, and changing the
  jailbreak is a change to iOS: **APPROVAL**.
- **Slate OS on the flash beside that iOS**: stage 2c.  Almost all of the
  13 GB that is iOS's Data today could become Slate OS's.
- **Erasing iOS and giving the whole flash to a flash layer of Linux's
  own** is technically the simplest storage design and is ruled out by the
  first point: with iOS gone nothing starts Linux.  It would also depend on
  Apple continuing to sign 9.3.5 for the way back.  Not proposed.

The recovery position through all of it: iOS can be restored through
DFU for as long as Apple signs a version for this iPad (9.3.5 is signed
today); the cable route and every milestone keep working because they
need only a jailbroken iOS and a computer.

## 3. The plan, in stages

Each stage is useful by itself and leaves the earlier ones working.  The
recovery build (`milestone/ipad-youtube-20261203`) and the cable route
keep working through all of them: nothing here removes the present way of
booting.

### Stage 0 — questions (read-only)

1. The NAND's kind and geometry.  The probe looked for `ioreg` and found
   none on this iOS; the same facts are in iOS's device tree
   (`IODeviceTree:/arm-io/flash-controller0/disk`), which a small
   read-only tool can print, and in iOS's kernel log at boot.  **Reads
   only.**
2. Does `kloader` start the patched "upgrade" iBEC on iOS 9.3.5?  It
   already starts the kDFU iBSS on this iPad at every boot, so probably.
   Tested without installing anything: the files in `/tmp` on iOS (a RAM
   disk), started once.  **Writes nothing to flash**; if it fails the iPad
   reboots into iOS.

Outcome: which of B, C below are open at all.

**Results, 2026-12-03.**  Question 1 is answered, from Linux instead of
iOS: PPN, the geometry, and more -- the layout iOS uses, a working read
of iOS's partition table and System volume (`STORAGE_ARCHITECTURE.md`
section 9).  B and C are open.  Question 2 is still to do: it needs the
iPad in its jailbroken iOS on the cable.

### Stage 1 — start Android from the iPad's glass  (**APPROVAL**)

The Linux edition's PC-less route (`devices/a5/tools/k93-pcless.sh`,
written and used on another iPad 2 on iOS 6.1.3): iOS itself stores

    /kernelcache /ramdisk /devicetree     ~32 MB, the Android edition's boot bundle
    /usr/local/cascadia/kloader, iBEC.upgrade, /usr/bin/linux

on its System partition, and `linux` in a terminal on iOS (or a one-button
app) boots them.  Linux's `reboot` returns to iOS.

- **What is written:** about 33 MB of ordinary files, by iOS's own
  filesystem, to a partition with 105 MB free.  No partition table, no
  bootloader, no NVRAM.  iOS keeps booting exactly as before; the files do
  nothing until `linux` is run.
- **Undo:** delete the files (the installer's `remove`).
- **Risk:** low.  System at 98% full afterwards is the one thing to watch:
  iOS's own updates and some Cydia packages want room there.
- **What it gives by itself:** a start without the computer's USB boot.
  The system is still on the computer -- so this stage is only complete
  together with 2a, 2b or 2c.

### Stage 2a — the store over Wi-Fi (no flash involved)

The outer Linux joins the home network itself and reaches the same store
(the images as network block devices, the files over NFS) over Wi-Fi
instead of the cable; any always-on machine can serve it
(the computer, a Raspberry Pi, a NAS).

- **For:** no hardware to buy, nothing more written to the iPad.  The
  tablet works anywhere in reach of that network, on battery, with the
  dock connector free for the charger.
- **Against:** not independent -- it is a thin client of the house.  Wi-Fi
  here gave 2-3.5 MB/s: the system would start in minutes, not 48 s, and
  an application's first launch reads its code over the air.  (The USB
  cable gives 7 MB/s, and at that speed a first launch is already 7-11 s
  where the same launch from memory is 1-2.5 s: STORAGE_ARCHITECTURE.md 2.)  Two things
  would then want the one radio: the outer Linux (for the store) and
  Android's Wi-Fi service.  The design that avoids the conflict: the outer
  Linux owns the connection, Android sees a wired network (as it does in
  the emulator) and loses its own Wi-Fi settings screen.
- **Work:** `slate-android` (the store's address, waiting for Wi-Fi), a
  network bridge or NAT for Android, credentials kept in the boot bundle
  on the iPad (so: a bundle built per owner, never published).
- **Approval:** none for the flash.  It changes how Wi-Fi is managed, so it
  is the owner's call.

### Stage 2b — USB storage on the dock connector (no flash involved)

A Camera Connection Kit with a USB stick or SD card: `/system`, `/data`
and the GPU pack on it.  `slate-android` already takes block devices
(`STORE_KIND=none`).

- **For:** truly portable; iOS untouched; undone by pulling it out.
- **Against:** needs the adapter (not in hand); USB host mode has never
  been run on this board; the connector is then busy -- **no charging
  while Android runs**; the stick draws from the iPad's battery.
- **Approval:** none for the flash; a purchase.

### Stage 2c-read — Linux reading the iPad's flash (no approval: reads only)

**Done, 2026-12-03** (`STORAGE_ARCHITECTURE.md` section 9).
`android/nand/k93nand` mounts iOS's flash map in 6 s and serves System as
a read-only block device; Linux mounts it as HFS+; 509 MiB of it checked
against Apple's own signed page hashes without one difference; 9 MB/s,
faster than the cable.  It wrote nothing.

A read-only loop device over a 511 MiB file on that mount reads
correctly too: that is the form a system image there would take.

Still to do here, all read-only: the reader started from the boot
ramdisk before Android (today it was started by hand), and the same
reads after iOS has run again, to see the map follow iOS's changes.

### Stage 2c-ro — Android's system on the flash, written by iOS, read by Linux  (**APPROVAL**)

New on 2026-12-03, and the cheapest route to "the system is on the
tablet".  iOS copies four files onto its System partition (over ssh, as
the boot files of stage 1 would be); Linux reads them with stage
2c-read's reader.  **Linux never writes to the flash.**

- **What it gives:** the kernel, Android's system image and the GPU data
  on the tablet.  With stage 1, the tablet starts Android with no
  computer; with stage 2a or 2b for `/data`, it runs without one.
- **What it does not give:** applications and user data on the flash.
  They need a writer (stage 2c).
- **What it needs from the owner:**
  1. stage 1's approval (33 MB of boot files on System), and
  2. room: 289 MiB in all against 125 MiB free.  Either 165 MiB of iOS's
     own files are removed from System -- the keyboard dictionaries
     (`/System/Library/LinguisticData`, 266 MiB) are the obvious
     candidate; iOS would keep working, typing would lose its word
     suggestions; **not tested, and it changes iOS** -- or the system
     image is made smaller (it holds 30 MB that could go; not 165).
- **Way back:** delete the four files; put the removed iOS files back
  from the image of System taken today (2 GB, on the computer), or
  restore iOS.
- **Risks:** iOS's own writes only, to its own filesystem.  A System
  partition filled to the last megabyte is a known way to upset iOS:
  leave 50 MiB free.  Linux's HFS+ does not replay iOS's journal: the
  files are synced and iOS shut down cleanly before they are trusted.

### Stage 2c — an Android volume on the iPad's NAND  (**APPROVAL, several**)

Stage 0 says PPN, so this is open.  Read first what section 9 of the
storage document found: the port's writer was proved on another layout.  The Linux edition's layout on the iPad mini:
iOS shrinks its own Data partition, a third LwVM volume is added, and
Linux writes there through the port's own implementation of Apple's flash
translation layer.

- **For:** the real thing: system, applications and data on the tablet,
  nothing attached.
- **Against, plainly:**
  - That driver and installer are checked on **iOS 8.4.1 only** and refuse
    anything else.  This iPad is on 9.3.5.  Going to 8.4.1 is a **full
    restore of iOS: everything on the iPad is erased** (Legacy iOS Kit,
    through kDFU).  It would also allow an untethered jailbreak, which
    removes the "open Carbon first" step.
  - The driver was written for the mini's flash geometry; the iPad 2's
    needs porting and its own validation.
  - Apple's FTL is global: a wrong write does not damage one volume, it
    can damage the map for all of them, iOS's included.  The mini's work
    had one such incident (`devices/a5/docs/research/
    p105-nand-incident-20261116.md`).  Recovery from the worst case is a
    DFU restore, which erases the iPad.
- **Approvals, one at a time:** (1) the iOS downgrade and erase; (2) the
  first read-only mount of the FTL by Linux on this iPad; (3) shrinking
  Data; (4) writing the new partition table; (5) the first write to the
  new volume.  A full backup of the iPad before (1), and a raw dump of the
  NAND before (4).
- **Work:** several sessions before any write: port, offline validation
  against a raw dump, a recovery tool.

If stage 0 says raw NAND: 2c is not available (no driver exists for this
flash; writing one is a research project of its own).

## 4. Recommendation

1. **Stage 0 now** -- it only reads, and it decides the rest.
2. **Stage 1** when the owner approves 33 MB of files on System.
3. **Stage 2a** as the first way to use the tablet off the cable: it costs
   nothing and risks nothing, and it shows whether a start from the glass
   and a day on battery hold up in practice.
4. **Stage 2b** if an adapter can be had: the first truly portable form.
5. **Stage 2c-read**: done on 2026-12-03.
5a. **Stage 2c-ro** after stage 1, if the owner will give up 165 MiB of
   iOS's files: the system on the tablet's own flash with no new writer.
6. **Stage 2c** only as a deliberate decision to give this iPad to Slate
   OS: it erases the iPad once and puts a new writer on Apple's flash.

**Decisions that are the owner's**, in the order they come up:

| decision | what it changes on the iPad | way back |
|---|---|---|
| Stage 1: 33 MB of boot files on iOS's System, written by iOS | System has 125 MiB free; iOS itself is untouched | `k93-pcless.sh remove` |
| Stage 2c-ro: Android's system image on System too, after removing 165 MiB of iOS's files (which ones) | iOS loses those files | copy them back from today's image of System, or restore iOS |
| the jailbreak: stay with Carbon (a tap at every power-on) or change to one with an untether (hands over by itself) | iOS's jailbreak files | a restore of iOS |
| Stage 2c: go to iOS 8.4.1 (the version the port's writer is proved on; erases the iPad), or have a writer developed for 9.3.5's layout (no erase, months, and the first writes are the risk) | everything, or nothing until the first write | a DFU restore, which erases |
| how much of Data becomes Slate OS's | iOS's Data shrinks | a restore |

Until then the cable route stays the supported one.

## 5. What can be prepared without approval

All on the computer or in RAM; none of it has been started:

- the Android edition's boot bundle wrapped for the PC-less route
  (`scripts/make-pcless.py --board k93`), and the installer's dry run;
- `slate-android` reading its store's address from the bundle, and a
  store reachable over Wi-Fi (2a), tried first with the cable still in;
- the read-only device-tree question of stage 0;
- a store image sized for a 16 GB stick (2b).

## 6. Power: what a standalone tablet still needs

Observed on the iPad under Android (HARDWARE_SUPPORT.md has the rows):

| | state |
|---|---|
| battery level, voltage, temperature, charging state | read by Android from the gauge; shown in the status bar |
| charging | works while the cable is in (the PMU's own doing) |
| backlight | Android's (the lights HAL writes the PMU's WLED): the brightness setting reaches it, the screen dims after its timeout, and Android's sleep turns it off -- read back from the driver, 2026-12-03 |
| sleep | Android's own sleep (injected as a key event over adb) puts the backlight at 0 and the composer draws nothing; a wake event brings both back.  The kernel has **no suspend-to-RAM** for this SoC, so the CPUs only idle.  Not measured: how long the battery lasts that way |
| power key, volume keys, Home | in the kernel as `gpio-keys` with a key layout; **not yet pressed under Android** -- needs the owner's finger |
| shutdown | `slate-android stop` returns to the outer Linux; the outer Linux's `poweroff`/`reboot` return to iOS.  Android's own "Power off" is not wired to that yet |
| wake | from a dark screen: by key, once keys are verified.  From power off: iOS boots; then section 2's minute |

To do before a standalone tablet is pleasant, none of it risky: wire
Android's power-off and reboot to the outer Linux's; verify the keys; make
the power key put Android to sleep (it already blanks the screen); measure battery
drain in that state and playing video.

## 7. Coexistence with iOS, and recovery

- Stages 1, 2a and 2b leave iOS as it is: same partitions, same data, same
  boot.  iOS is what the iPad boots into every time; Android is started
  from it and `reboot` returns to it.  That is the dual boot.
- Recovery at those stages is "hold Home + Power": iOS boots.  The
  milestones in `/mnt/development/SlateAndroid/milestones` restore any
  earlier Android build to the store (`android/scripts/milestone.sh
  restore NAME`).
- Stage 2c is the only one where recovery can mean restoring iOS.

## 8. Future milestone: starting without the Jailbreak tap (on hold)

**Status: on hold, by the owner's decision of 2026-12-04.  Nothing was
downloaded to the iPad, nothing was installed, and nothing in the present
start (the owner taps Jailbreak in Carbon; the hand-over daemon does the
rest) was changed.**  That start stays the supported one for Alpha 0.1.

What the owner asked for, before putting it on hold: to see whether an
untethered jailbreak could replace the manual tap in Carbon, which fails
now and then ("Exploiting" and no more; cured so far by restarting iOS and
trying again), and so eventually let the tablet go to Slate OS by itself.
Their conditions for it, which stand for whoever resumes this: verify
compatibility with this iPad and iOS first; check the latest release and
its known issues; verify that Apple's restore is still available;
determine the storage it needs and how it sits with Carbon; establish a
recovery procedure and a reliable way to remain in iOS; keep the
hand-over daemon and its guards intact; **report before installing
anything.**

The assistant's investigation of the untether itself was stopped by its
safety system partway and is not to be picked up again by it; a later
session should not expect this assistant to carry that part.  What was
established before that, all from public pages and from the iPad's own
answers, and none of it a verdict:

| question | found | not found |
|---|---|---|
| Is Apple's restore still there? | on 2026-12-04 ipsw.me listed iOS 9.3.5 (13G36) as **signed** for iPad2,1, and no other version | not tried; signing can end without notice |
| Room on iOS's System partition | 11 MiB free (iOS's own `df`, that morning), with Slate OS's files on it | what an untether would need |
| Compatibility with this iPad on 9.3.5, known issues, coexistence with Carbon | -- | **not established** |
| Recovery, and staying in iOS | -- | **not designed.**  It is the part that matters most: with iOS jailbroken at every start, the hand-over daemon would run at every start, and the only way to stay in iOS would be its stay switch |

Nothing here should be read as a recommendation to install.
