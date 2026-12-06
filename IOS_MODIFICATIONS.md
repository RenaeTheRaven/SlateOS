# What has been changed on the iPad's iOS

Every change made to the owner's iPad 2 (iOS 9.3.5, 13G36) for the
standalone installation, in the order it was made, with the way back.
Everything here was done **by iOS itself over ssh** (ordinary files written
by iOS's own filesystem); nothing in this list is a raw write to the flash,
a partition change, or a change to the boot chain or NVRAM.  The tool is
`android/scripts/ios-standalone.sh`; it appends each step to
`/mnt/development/SlateAndroid/ios-standalone.log` on the computer and, once
`/slate` exists, to `/slate/CHANGES.txt` on the iPad.

The owner's approvals (2026-12-03): the removable boot files, after the
loader was verified; the removal of unneeded keyboard dictionaries, backed
up first, with recovery verified and iOS's essential functions kept.  Not
approved: erasing iOS, raw NAND writes, the untethered jailbreak (to be
investigated only).

Later (2026-12-05/06): the owner installed the iocaste untether
themselves (it is not Slate OS's, and nothing here installs it), and
approved one test file on Data for the storage checks, the installation
of a kernel alone with the previous one kept, and the two launchers.
Still not approved, and not done: erasing iOS, any raw write to the
flash, a partition or boot-chain change, a start without a request.

## Before anything was changed

| | |
|---|---|
| System (`/`) | 2041 MiB, 104 MiB free |
| Data (`/private/var`) | 13.2 GiB, 700 MiB used |
| jailbreak | Carbon, semi-untethered (`/.installed_carbon`); OpenSSH and Cydia are the only launch daemons in `/Library/LaunchDaemons` |
| language, keyboards | en-AU; no additional keyboards configured |
| a full image of System, read off the flash by Linux and verified against iOS's own hashes | `ipad-runs/20261203-nand/ios-system.hfsx` (not in the repository) |

## Log

| # | when (UTC) | what | on the iPad | way back |
|---|---|---|---|---|
| 1 | 2026-12-03 10:23 | probe | nothing changed (reads only) | - |
| 2 | 2026-12-03 10:26 | backup of `/System/Library/LinguisticData` to the computer: 341 files, 430 MiB, file count equal to iOS's | nothing changed | - |
| 3 | 2026-12-03 10:26 | loader test | two files in `/var/tmp` (Data, not System): `slate-kloader`, `slate-iBEC.stay`, and a log; kloader run once | delete them; iOS clears `/var/tmp` itself |
| 4 | 2026-12-03 10:39 | loader test result | the iPad came up in Recovery under the patched iBEC (CPID 8940, BDID 4) and was sent back to iOS with `reboot` | - |
| 5 | 2026-12-03 10:46 | rehearsal: `RequiredAssets_cy.bundle` removed, restored from the backup, compared | contents equal to the backup (the files are now stored uncompressed, as every restored file will be) | - |
| 6 | 2026-12-03 10:47 | **48 dictionary bundles removed** from `/System/Library/LinguisticData` (every `RequiredAssets_<language>.bundle` except `en`, `zh`, `zh-Hans`, `zh-Hant`, `ko`, `tr`; the list is in `/slate/REMOVED-FROM-IOS.txt`) | System free: 104 -> 276 MiB | `ios-standalone.sh dict-restore` (238 MiB uncompressed; fits at once when `/slate` and the boot files are removed first, or language by language at any time) |
| 7 | 2026-12-03 10:49 | **Android's store** in `/slate`: `system.sfs` (200,978,432 bytes), `ramdisk.img`, `gpu/sgx2d/` (11 files), `MANIFEST.sha256`, `CHANGES.txt`, `REMOVED-FROM-IOS.txt`; each file read back from the iPad and compared (SHA-256) | System free: 74 MiB | `ios-standalone.sh store-remove` |
| 8 | 2026-12-03 10:51 | **boot files**: `/kernelcache` (37,900,700 bytes), `/ramdisk`, `/devicetree`, `/usr/local/cascadia/kloader`, `/usr/local/cascadia/iBEC.upgrade`, `/usr/bin/linux`; size and SHA-1 checked on the iPad before they were renamed into place | System free: about 37 MiB | `ios-standalone.sh boot-remove` |
| 9 | 2026-12-03 10:53 | `linux` run on iOS over ssh (kloader) | nothing written by it: the iBEC it starts has its environment and boot-record writes patched out | - |
| 10 | 2026-12-03 11:34 | boot files replaced by the build with the Wi-Fi driver fix (`boot-remove`, `boot-install`); `/slate/data-seed.sfs` added (28,647,424 bytes, read back and compared) | System free: about 10 MiB | `boot-remove`, `store-remove` |
| 11 | 2026-12-03 11:52 | `/slate/ramdisk.img` replaced by the one whose SELinux policy labels overlayfs (1,099,890 bytes, read back and compared) | - | `ramdisk-install` with the older file, or `store-remove` |
| 12 | 2026-12-03 12:54 | Hand-over daemon installed: `/usr/local/cascadia/slate-handover` (1,612 bytes) and `/Library/LaunchDaemons/org.slateos.handover.plist` (488 bytes), both read back and compared. It writes `/var/log/slate-handover.log` and `/var/root/slate-handover/last`; the switch is `/var/mobile/Media/Slate/stay-in-ios` | - | `ios-standalone.sh handover-remove` (the two files; the log, the state folder and the switch are plain files on Data and can simply be deleted) |
| 13 | 2026-12-03 12:57-13:38 | Hand-over daemon replaced three times as it was debugged on the iPad (kloader as a child; one loader per start of iOS; wait until iOS has settled); now 4,171 bytes, sha256 `b3f19b79...`; the plist gained `AbandonProcessGroup` (535 bytes). A test folder `/var/root/slate-memtest` existed for two minutes and was removed. iOS wrote its own reports of the two failed attempts (one memory kill, one kernel panic in kloader, one reset record) in its crash-report folder | - | as row 12 |
| 14 | 2026-12-04 03:20 | hold: `stay-in-ios` set 64 s after the wait began (the owner's Jailbreak tap) | one file in Data (`/var/mobile/Media/Slate/stay-in-ios`), removed again by row 17 | - |
| 15 | 2026-12-04 03:24 | **Android's store replaced** in `/slate`: image 31 in 64 KiB blocks, `system.sfs` 200,880,128 bytes (sha256 `6bcbaf5106a5...`), `data-seed.sfs` 29,089,792 bytes (`ea32f3c2b8d8...`), `ramdisk.img`, `gpu/sgx2d/`, manifest; the old image and seed were removed first (no room for two); each file's size and sha256 checked on the iPad | System: 10 MiB free, as before | `ios-standalone.sh store-install` with the pack of milestone `ipad-standalone-20261203`, or `store-remove` |
| 16 | 2026-12-04 03:24-03:26 | **boot files replaced**: `/kernelcache` 38,420,252 bytes (kernel bundle e1a6220c: the Wi-Fi bus fixes, quiet console, flash tools), `/ramdisk`, `/devicetree`, `kloader`, `iBEC.upgrade`, `/usr/bin/linux`. The first attempt stopped with "No space left on device": the port's installer writes the new kernel beside the old one, and 10 MiB free do not hold 38 MB. It left a partial `/kernelcache.new` and the old files untouched. `boot-install` now removes such a remnant, and the old `/kernelcache` when there is no room for two, before it copies; the second run verified all six files | between the two runs System was full for about a minute; iOS showed nothing of it | `ios-standalone.sh boot-install` with the older bundle, or `boot-remove` |
| 17 | 2026-12-04 03:26 | go: hand-over armed again; `linux` run over ssh | nothing written | - |
| 18 | 2026-12-04 08:02-08:05 | **boot files and store replaced** by the build with the boot splash (the old `/kernelcache` removed first: System had 10 MiB free); hand-over armed again | `/kernelcache` (sha256 `eefa38f91c08f0e0...`), `/ramdisk`, `/devicetree`; `/slate` 229 MiB; System 9 MiB free | `milestone.sh restore`, then `store-install` and `boot-install` |
| 19 | 2026-12-04 08:26 | store replaced once more (the same build, a corrected image) | `/slate` 229 MiB | the same |
| 20 | 2026-12-05 | **the iocaste untether, installed by the owner** (not by this tooling; not in the repository) | iOS starts jailbroken; the hand-over daemon therefore runs at every start of iOS | the owner's to remove |
| 21 | 2026-12-05 | `stay-in-ios` set, and left set: with the untether the daemon would otherwise hand over at every start of iOS | one file in Data (`/var/mobile/Media/Slate/stay-in-ios`); the daemon's log says "stay-in-ios: staying" at each start | `ios-standalone.sh go` (not run since; a start without a request is not approved) |
| 22 | 2026-12-06 | storage checks: one test file of 1 GiB on Data, written by iOS with `dd` | `/private/var/slate-test/container.img`; **still there** | delete that one file |
| 23 | 2026-12-05 23:32 | **kernel replaced alone** (`kernel-install`): the installed kernel kept first on the computer and on Data, compared by sha256 | `/kernelcache` is bundle 4da5bc1b (39,123,548 bytes, sha256 `4b00d5b40eee6747...`); `/private/var/slate-recovery/kernelcache-eefa38f91c08f0e0` | `kernel-restore` (**not yet exercised**) |
| 24 | 2026-12-05 23:35 | **first launcher** (`launcher-install`): an icon and a root helper started by launchd | `/Applications/SlateOS.app`, `/usr/local/cascadia/slate-launch`, `/Library/LaunchDaemons/org.slateos.launch.plist` (loaded); the hand-over daemon untouched | `launcher-remove` |
| 25 | 2026-12-06 00:11, 00:26 | first launcher's helper replaced twice (the ten-minute rule taken off the icon's path; waits up to 480 s for iOS to settle) | `/usr/local/cascadia/slate-launch` | the same |
| 26 | 2026-12-06 01:27, 01:35 | **native launcher** (`launcher2-install`), beside the first: the app (signed on the iPad by `ldid -S`, ad hoc), a root helper started by launchd | `/Applications/SlateLauncher.app`, `/usr/local/cascadia/slate-launch2`, `/Library/LaunchDaemons/org.slateos.launch2.plist` (loaded); its request and status files in `/var/mobile/Library/Slate/` | `launcher2-remove` |
| 27 | 2026-12-06 01:29-01:42 | native launcher tested: a root-only `dry-run` flag set and removed again; `debug-snapshot` set so that the app saves pictures of its own screen | `/var/mobile/Library/Slate/debug-snapshot` and `snap-NN.png` there (**still there**) | delete them |
| 28 | 2026-12-06 01:45-02:05 | three starts from the native launcher (`slate-launch2` ran the loader) | nothing written but the helper's log and its two state files in `/var/root/slate-handover/` | - |

The six dictionaries that are left stay: the owner said so on 2026-12-03
("Preserve the remaining dictionaries").  English typing is not affected by
the removal; keyboards of the 48 removed languages, if added later, come
without autocorrection until their bundle is restored.

Times are UTC; the test iPad's clock is ten hours ahead.

On the iPad and not Slate OS's: the jailbreak and the untether.

iOS after the removal: booted three times since (after the loader test and
after two resets), Carbon ran, ssh and Cydia's daemons loaded.  Typing in
English is the owner's to confirm.  System is nearly full now (about 10 MiB
free): a Cydia package that installs to `/` may not fit until `/slate` or
the seed is removed.
