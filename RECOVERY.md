# Recovery — Slate OS, Android edition, Alpha 0.1 (iPad 2 Wi-Fi)

What to do when something goes wrong, from the mildest case to the worst.
Slate OS runs beside an untouched iOS: it never writes to the iPad's
flash, so **iOS is always the way back**, and every file Slate OS needs on
the iPad was put there by iOS and can be taken off by iOS
(IOS_MODIFICATIONS.md lists each one).

Commands are run on the computer, in the worktree, unless they start with
`slate-android` (those are typed on the tablet's Linux:
`ssh -i ~/.ssh/cascadia root@10.55.0.2`).

## 1. Back to iOS

| situation | what to do |
|---|---|
| Android is running, the cable is in | `ssh -i ~/.ssh/cascadia root@10.55.0.2 'slate-android stop; reboot'` -- iOS is up 30-140 s later |
| Android is running, no cable | hold **Power + Home for 10 s** until the Apple logo; iOS starts.  With `/data` in memory nothing is lost that would have been kept anyway; with `/data` on the computer the launcher repairs it at the next start (section 4) |
| the screen goes black after the Jailbreak tap, then the Apple logo appears by itself and iOS is back | the loader crashed iOS (about one hand-over in seven here; iOS's panic report names `kloader`).  Nothing is lost.  Wait until 10 minutes after the tap (the hand-over's guard), restart iOS, tap Jailbreak again |
| the screen stays dark after the hand-over | press **Home once** (the loader leaves the iPad asleep; that is normal).  **After the press the screen stays black for roughly half a minute, until Android's boot animation: that is the kernel starting without text, not a hang.**  Still black two minutes after the press: Power + Home for 10 s, and iOS starts |
| Jailbreak was tapped, iOS settled, and the screen never goes black | the hand-over's guard is keeping iOS (a hand-over less than 10 minutes ago), or the loader gave up ("failed to get kernel_base" in `/var/log/cascadia-linux.log` on iOS: seen in one iOS session, not investigated).  Either way: wait out the 10 minutes, restart iOS, tap Jailbreak again |
| the tablet reset by itself to the Apple logo | a kernel panic (`panic=10` restarts into iOS).  Nothing to repair.  If it was on the cable, `ipad-runs/kernel-follow-*.log` on the computer has the kernel's last words |

iOS after any of these is not jailbroken until **Carbon -> Jailbreak** is
tapped again (the jailbreak is semi-untethered).  That tap is also what
starts Slate OS, see the next section.

## 2. Staying in iOS

Tapping Jailbreak hands the tablet over to Slate OS by itself (the
hand-over daemon).  To use jailbroken iOS instead:

```bash
android/scripts/ios-standalone.sh hold     # start this, THEN tap Jailbreak: iOS stays
android/scripts/ios-standalone.sh go       # later: hand over again at the next jailbreak
```

Without a computer: don't tap Jailbreak.  iOS without the jailbreak never
hands over.  The daemon also refuses to hand over twice within ten minutes
and more than once per start of iOS, so a fault cannot loop.

## 3. Android does not start, or starts wrong

| symptom | cause, and the way out |
|---|---|
| on the cable, "store: a cable, but no store on the computer" and then the flash store | the store's container is not running: `android/scripts/store.sh up`, then `slate-android stop; slate-android start` |
| "System UI isn't responding", minutes to boot, Wi-Fi dead | the Wi-Fi chip's bus hung at the start (2026-12-03).  The launcher's guard restarts the chip by itself within about 30 s and says so (`dmesg \| grep slate-android`).  By hand: `slate-android wifi-restart` |
| an application or `com.android.phone` "has stopped" right after a start from the flash | look before restarting anything: `slate-android logcat -d -b crash`.  (2026-12-03: the package manager deleting data on an overlay it could not label; fixed in the ramdisk since) |
| a new system image does not boot | put the last milestone back: `android/scripts/milestone.sh list`, `milestone.sh restore NAME` (Android stopped on the tablet first), `slate-android start` |
| a new boot bundle does not boot (dark screen for good after Home) | Power + Home 10 s, Jailbreak, then boot the bundle that last worked: copy it from `/mnt/development/SlateAndroid/store-backup/staging-bundle-*-booted.bin` to `devices/a5/output/staging-bundle.bin` and `android/scripts/ipad-boot.sh` |
| the standalone start fails after new files were installed on the iPad | iOS still boots.  Jailbreak with `hold`, then `ios-standalone.sh boot-remove && boot-install` and `store-install` with the milestone's files (`milestones/NAME/pcless`, `milestones/NAME/standalone`) |

## 4. `/data`

- **In memory** (the tablet on its own): nothing to recover; every start
  begins from the seed.
- **On the computer** (`store/data.img`): the launcher runs `e2fsck -p`
  before every mount.  After an unclean stop it replays the journal and
  says "the journal was replayed"; verified on the iPad on 2026-12-04 with
  the disk cut mid-write.  If the damage is beyond `-p`, the launcher does
  **not** mount the image: it starts Android in memory, says "NOTHING of
  this session will be kept", and `slate-android status` shows it.  Then,
  on the computer, with Android stopped:

  ```bash
  cp --sparse=always store/data.img store-backup/data-$(date +%Y%m%d)-damaged.img   # first
  e2fsck -f store/data.img          # answer its questions; or restore a backup:
  cp --sparse=always store-backup/data-YYYYMMDD-....img store/data.img
  ```

  Backups are plain copies taken with Android stopped; nothing makes them
  automatically.

## 5. Taking Slate OS off the iPad

All of it, in iOS (jailbroken, on the cable, `hold` first):

```bash
android/scripts/ios-standalone.sh handover-remove   # the daemon
android/scripts/ios-standalone.sh boot-remove       # kernel, ramdisk, device tree, loader
android/scripts/ios-standalone.sh store-remove      # /slate
android/scripts/ios-standalone.sh dict-restore      # the 48 keyboard dictionaries, from the backup on the computer
android/scripts/ios-standalone.sh status            # what is left: nothing
```

The jailbreak itself (Carbon, OpenSSH, Cydia) was there before and is not
Slate OS's to remove.

## 6. If iOS itself will not start

This has not happened, and nothing Slate OS does writes to the flash.  If
it ever does:

1. Power + Home 10 s; try again.
2. Recovery mode (hold Home while plugging in the cable) and an **Update**
   in iTunes / Finder, which keeps the data.
3. **Restore**, which erases the iPad.  It needs Apple to be signing
   iOS 9.3.5 for the iPad 2 still: on 2026-12-04 ipsw.me listed 9.3.5
   (13G36) as signed for iPad2,1.  Not tried; check again before relying
   on it.

The image of the whole flash taken on 2026-12-03
(`ipad-runs/20261203-nandfull/`, verified by a second read) is a record of
what was there.  It **cannot be written back** by anything in this
project.

## 7. What is kept, and where

| | where |
|---|---|
| milestones (system image, ramdisk, boot bundle, standalone pack, commit) | `/mnt/development/SlateAndroid/milestones/`, tags `milestone/NAME` |
| every boot bundle that booted | `/mnt/development/SlateAndroid/store-backup/` |
| copies of `data.img` | the same directory |
| iOS's keyboard dictionaries | `/mnt/development/SlateAndroid/ios-backup/` |
| the flash image | `/mnt/development/SlateAndroid/ipad-runs/20261203-nandfull/` |
| what was changed on the iPad, step by step | IOS_MODIFICATIONS.md, `/slate/CHANGES.txt` on the iPad |
