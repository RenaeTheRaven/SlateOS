# Slate OS, Android edition: Alpha 0.2

**An experimental pre-release, `v0.2.0-alpha`, 2026-12-06.** Every gate
in section 2 passed that day and the owner approved the publication.
Alpha 0.1 (`v0.1.0-alpha`) stays as it is.

In short:

- **Starts without a computer.** With an untethered jailbreak on the
  iPad (the owner's; not part of Slate OS), iOS starts jailbroken, and
  Slate OS starts from a tap in iOS and one press of Home. Three of
  three such starts reached Android's home screen with the cable out.
- **A native launcher in iOS**: one black screen with readiness and
  battery checks, a Launch button, live status, the reason for a delay
  or refusal, and Cancel. Nothing starts by itself.
- **27% less standby current**: 296 mA asleep with Wi-Fi connected,
  against about 406 mA in Alpha 0.1 (a 29-minute measurement, not a
  full discharge).

One iPad (iPad2,1, K93AP, iOS 9.3.5) was used for everything called "on
the iPad" below. As with Alpha 0.1, the release is source: no images are
published, and a built system needs firmware made from your own
device's files.

## 1. What is new since Alpha 0.1

| | | seen where |
|---|---|---|
| boot splash | a picture from early in the start until Android's own animation | on the iPad (2026-12-04) |
| standby | with the screen off the SoC is put into its lowest performance state | on the iPad (2026-12-05/06) |
| GPU | powered down when nothing has used it for 3 s; clocks gate | on the iPad |
| touch | the driver's control device is removed properly; the driver can no longer be unbound by hand | on the iPad (25 sleep/wake cycles, 6 digitizer restarts) |
| manual start from iOS | a native launcher on the iOS home screen (readiness and battery checks, live status, reasons for a delay or refusal, Cancel) starts Slate OS on request; nothing starts by itself | on the iPad (2026-12-06: dry runs, cancellation, 3 of 3 starts from the flash) |
| untethered jailbreak | with an untether installed by the owner, iOS starts jailbroken, so a start needs no computer and no jailbreak tap | on the iPad |
| kernel replaced alone | `kernel-install` keeps the kernel it replaces on the computer and on the iPad; `kernel-restore` puts it back | install on the iPad; **restore not yet exercised** |
| Mesa | cross-compiled natively (11 times faster than under emulation); its licence notice is in the image | build; notice checked in a rebuilt image |
| image scan | `image-scan.py` reads an image for firmware, personal strings and firmware-like names before it is given away | on the computer: both images clean |
| two iOS devices on one computer | the tools pick the iPad by USB product | on the computer |

Not in the release: any write to the flash, any change to iOS's
partitions or boot chain, the hardware video decoder, the panel
power-off (it exists only as a hand experiment that left the screen
black until a restart), cameras, the iPhone 4S and iPod touch 5 work.

## 2. Validation gates

A gate passes only on the iPad, read by the computer, unless it says
otherwise.

| # | gate | state | evidence |
|---|---|---|---|
| 1 | the kernel passes the cable test: touch, 25 sleep/wake cycles, sound and GPU start while dark, video after the cycles | **passed** 2026-12-06 | `ipad-runs/20261206-cable-test/` |
| 2 | the installed kernel starts from the iPad's flash, cable out, by a manual start | **passed** 2026-12-06 10:29 (first launcher): boot completed 56 s after the kernel, touch and Wi-Fi working | `ipad-runs/20261206-launcher/` |
| 3 | the previous kernel and the ways back are kept: old kernel on the computer and on the iPad, a restart returns to iOS, a start from the computer still works | **passed** (kept, restart seen, cable start seen 10:03 and 10:12); `kernel-restore` itself not exercised | ANDROID_DEVELOPMENT.md |
| 4 | nothing starts by itself: `stay-in-ios` set, and iOS stays after a restart | **passed** (log: "stay-in-ios: staying" at every iOS start of 2026-12-06) | `/var/log/slate-handover.log` |
| 5 | the native launcher runs on the iPad: screen as designed, checks correct | **passed** 2026-12-06 (portrait; the app's own pictures and the owner's description). Landscape not looked at | `ipad-runs/20261206-launcher2/` |
| 6 | cancellation: Cancel, and leaving the app, each stop a pending start; nothing is handed over | **passed** 2026-12-06 by the owner's taps (Cancel after 1 s, Home after 2 s), twice, by `launcher2-test` under launchd, and once in a real session: Cancel 2 s into the wait before start 3, then a second request that started | the same; the helper's log |
| 7 | standalone starts repeated with the native launcher: 3 of 3 reach Android's home screen from the flash, cable out | **passed** 2026-12-06: 3 of 3; boot completed 59, 55 and 60 s after the kernel; no kernel warning; touch and internet in each | `ipad-runs/20261206-launcher2/start-N-summary.txt` |
| 8 | standby consumption of the installed kernel, cable out, screen off, measured | **passed** 2026-12-06: 28.8 minutes, mean 296 mA, median 276 mA (Alpha 0.1: about 406 mA) | POWER_MANAGEMENT.md section 10 |
| 9 | no write to the flash: the flash is reached only through a read-only device | **passed** as far as the running system shows (2026-12-06, flash session): the flash reader's block device is read-only, its file system is mounted read-only, there are no MTD devices. The reader's source was not re-read for this | the session of POWER_MANAGEMENT.md section 10 |
| 10 | the system image built from the release source scans clean and carries the Mesa notice | **passed** 2026-12-06 for the image built from a clone of the staged release copy: clean, notice present, 1394 of 1396 files byte for byte the development image's | `image-scan.py`; ANDROID_DEVELOPMENT.md |
| 11 | the publication copy is scrubbed and scanned (credentials, personal strings, Apple material), and builds from a clean clone | **passed** 2026-12-06: scrubbed, staged, scanned with the three devices' identifiers and the private patterns (only the kinds of hit Alpha 0.1's audit had looked at, in the same files), built from a fresh clone (Android and Mesa incrementally, in the trees Alpha 0.1's clone test built from nothing) | ANDROID_DEVELOPMENT.md; `clonetest/results-alpha02.txt` |
| 12 | documents: limitations and security warnings kept; every claim says where it was seen | **passed** 2026-12-06: INSTALL.md B.6, RECOVERY.md sections 2, 3, 5 and 7, IOS_MODIFICATIONS.md rows 18-28 written for this release; README's limitations and SECURITY.md carried over unchanged | the documents |

## 3. Known limitations (carried over unless changed)

- Every start still needs iOS: Slate OS is started from a running,
  jailbroken iOS, and a restart returns to iOS.
- After the hand-over the screen is dark until Home is pressed once.
- A start soon after iOS has started waits until iOS is calm, up to
  eight minutes.
- One start for each start of iOS: after a start that did not happen,
  iOS has to be restarted.
- In the launcher, the "iOS activity" line is not refreshed while a
  start is pending; the text under the status is.
- The screen's panel stays powered while asleep; it is the largest
  remaining standby consumer (about 150 mA by the hand experiment).
- Everything listed in ALPHA_0.1.md section 4 that is not named in
  section 1 above.

## 4. Recovery procedures that have not been exercised

The way back that **has** been used, many times: holding Power + Home
restarts into iOS, which nothing here changes. These have not been run
on the iPad:

| procedure | state |
|---|---|
| `kernel-restore` (putting back the kernel that `kernel-install` kept) | never run. The kept kernel's checksum was compared when it was kept. The tried way to change a kernel back is `boot-remove` and `boot-install` with an earlier bundle |
| `launcher2-remove`, `launcher-remove` | never run; the installs were |
| `handover-remove`, `store-remove` | never run |
| `dict-restore` (all 48 keyboard dictionaries back) | one bundle was removed, restored and compared as a rehearsal; the whole set never |
| `go` with an untether (a start at every start of iOS) | never run, and switched off in this release |
| an **Update** or **Restore** of iOS through iTunes / Finder | never tried (RECOVERY.md section 6) |
| writing the saved flash image back | impossible with anything in this project |

Exercised for this release: `launcher-off` (2026-12-06, as a dry run:
the launcher says it is switched off and refuses a start), Cancel, and
leaving the app.

## 5. Not verified

- Any iPad other than the one used; any iOS other than 9.3.5.
- `kernel-restore`.
- A build on a second computer.
- A build of Android from nothing at this release (Alpha 0.1's was; this one
  added one patch to that tree).
- The launcher in landscape; a refusal shown on the screen during a real
  start; a start at low battery.

## 6. Credits

- **Project Cascadia** (rzxvx and its contributors, GPL-2.0) is what
  Slate OS is built on and boots through: the Linux port for Apple's A5,
  its drivers, its boot tooling and the loader that hands over from iOS.
  Their names are in Cascadia's own history, which `fetch-upstream.sh`
  fetches.
- The touch driver changed in this release is **Corellium**'s
  (`apple-z2.c`, 2020, from the Sandcastle port; based on Red Hat's
  `surface3_spi.c`).
- The **Android Open Source Project**, the **Linux kernel**, **Mesa**
  and the other projects in NOTICE.md sections 3 and 4.
- The jailbreak and the untether on the test iPad, and `ldid`, which
  signs the launcher there, are their own authors' work; none of it is
  in this repository.
- Community developers working on Linux and Android for old Apple
  devices, whose ports were read and compared while this release was
  made and who welcomed fixes sent their way. None of their code is in
  this release.

