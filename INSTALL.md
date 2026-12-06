# Installing Slate OS, Android edition — Alpha 0.1 (iPad 2 Wi-Fi, K93)

What Alpha 0.1 is: Android 8.1 (Go) started **from iOS** on an iPad 2
Wi-Fi (iPad2,1), with iOS left in place.  There are two ways to run it:

| | system image | what Android writes (`/data`) | needs |
|---|---|---|---|
| **A. on the cable** | served by the computer | kept, on the computer (`data.img`) | the computer and the cable, all the time |
| **B. on its own** | read from the iPad's flash (files iOS put on its System partition) | **in memory: gone at power-off**; every start begins from the seed | nothing after the tap in iOS |

Neither writes to the iPad's flash from Slate OS, and neither replaces
iOS.  Storage that survives without the computer does not exist in this
release and cannot be added without a flash driver that writes
(STORAGE_ARCHITECTURE.md section 12).

**Before anything**: this was developed and tested on **one** iPad 2 Wi-Fi
with iOS 9.3.5 (13G36).  Other A5 devices, other iOS versions and the 3G
models are untested.  RECOVERY.md is the way back from every step here.

## 0. What you need

- The iPad: iOS 9.3.5, **jailbroken with a jailbreak you start by hand**
  (Carbon here; it is semi-untethered: every restart of iOS undoes it
  until Jailbreak is tapped again), OpenSSH installed from Cydia.
- A Linux computer with docker, `adb`, `libimobiledevice`, about 250 GB
  for the AOSP tree and its build.
- The build: BUILD_INSTRUCTIONS.md sections 0-3 (AOSP image, kernel and
  boot bundle, the store).  The firmware files and the GPU pack are made
  on your own computer from your own device's firmware
  (RELEASE_PREPARATION.md section 3); none are in the repository.

## A. On the cable

1. iPad on the cable, in iOS, unlocked.  Open **Carbon**, tap
   **Jailbreak**, wait for the home screen to come back.
2. On the computer:

   ```bash
   android/scripts/store.sh up
   android/scripts/ipad-boot.sh
   ```
3. The iPad's screen goes dark after about a minute.  **Press Home
   once.**  (The loader leaves the iPad asleep; nothing shows that it is
   time.  The script says when.)
4. **After the Home press the screen is black at first**: the boot
   loader is working and draws nothing.  Then, 2 s after the kernel
   starts, **"Slate OS" with a bar and a line of text** that names the
   step the start has reached (Alpha 0.2; `android/splash/README.md`),
   then Android's boot animation, then the launcher: about 45 s after the
   kernel.  The bar moves when a step is reached, so it stands still
   while a step takes its time.  (Alpha 0.1 draws nothing until the
   animation.)  **Do not restart the iPad in that time**; give it two
   minutes before deciding that it hangs, and if it does, the line under
   the bar says where.
5. `adb connect 10.55.0.2:5555`; applications as in BUILD_INSTRUCTIONS.md
   section 6 (F-Droid; Aurora Store for Google Play's free applications).

Stop: `ssh -i ~/.ssh/cascadia root@10.55.0.2 'slate-android stop; reboot'`
-- iOS is back in 30-140 s.

## B. On its own

Done once, with the cable; afterwards the tablet needs only a tap.

**What this puts on the iPad** (all by iOS's own filesystem, all
removable, each step logged -- IOS_MODIFICATIONS.md shows the owner's):

| | where | size |
|---|---|---|
| boot files: kernel + ramdisk, device tree, loader, patched iBEC | `/kernelcache`, `/ramdisk`, `/devicetree`, `/usr/local/cascadia/`, `/usr/bin/linux` | 38 MB |
| Android's store | `/slate` | about 230 MB |
| the hand-over daemon | `/usr/local/cascadia/slate-handover`, `/Library/LaunchDaemons/org.slateos.handover.plist` | 5 KB |

iOS's System partition on a 16 GB iPad 2 has about 100 MiB free.  The
room comes from removing keyboard dictionaries of languages not in use
(430 MiB in all; backed up to the computer first, restorable).  **Which
ones go is your decision**: `dict-plan` shows the list before anything is
removed.

1. Steps A.1-A.5 first, and set Android up the way every start should
   find it (Wi-Fi joined, applications installed).  Stop Android
   (`slate-android stop`).
2. The seed and the pack, on the computer:

   ```bash
   android/scripts/standalone.sh seed-image
   android/scripts/standalone.sh seed
   android/scripts/standalone.sh pack
   devices/a5/tools/k93-pcless.sh build
   ```
   The seed holds your Wi-Fi network's name and key.  It stays on your
   computer and your iPad.
3. Back to iOS (`reboot` on the tablet).  On the computer, **before**
   tapping Jailbreak the first time after the daemon exists:
   `android/scripts/ios-standalone.sh hold`.  Then Carbon -> Jailbreak.
4. On the computer, in this order; each says what it will change and
   stops if a check fails:

   ```bash
   android/scripts/ios-standalone.sh probe
   android/scripts/ios-standalone.sh loader-test     # iPad restarts into Recovery and back; Jailbreak again
   android/scripts/ios-standalone.sh dict-plan
   android/scripts/ios-standalone.sh dict-backup
   android/scripts/ios-standalone.sh dict-rehearse
   android/scripts/ios-standalone.sh dict-remove
   android/scripts/ios-standalone.sh store-install
   android/scripts/ios-standalone.sh boot-install
   android/scripts/ios-standalone.sh start           # screen dark: press Home once
   ```
   Android should come up with the cable pulled.  With the cable in and
   the computer's store running, the tablet takes the computer's store
   instead (`slate-android status` says which); to see the flash start,
   stop the store, or have the cable out **before** the hand-over (the
   daemon's, step 5: pull it before the jailbreak tap).  Pulling it at the
   black screen is easy to get wrong, and pulling it after the Home press
   takes the computer's store away under a starting Android, which then
   waits for the cable.  If it does:

   **Replacing an installation** (a new image or kernel, later): System is
   nearly full by then (10 MiB free on the test iPad), so

   ```bash
   android/scripts/standalone.sh seed     # only if the seed should change (after seed-image, step 2)
   android/scripts/standalone.sh pack     # the new image, and the manifest: after the seed
   devices/a5/tools/k93-pcless.sh build   # only if the kernel changed
   MARGIN_KB=8192 android/scripts/ios-standalone.sh store-install   # the old image is removed first: no room for two
   android/scripts/ios-standalone.sh boot-install                   # likewise the old kernel
   ```
   Between the removal and the end of
   the copy the tablet starts only from the computer; iOS is not affected.
5. The daemon, so that no computer is needed again:

   ```bash
   # iOS, jailbroken, on the cable
   android/scripts/ios-standalone.sh handover-install
   android/scripts/ios-standalone.sh handover-test
   ```

6. **The launcher (Alpha 0.2).** An app on the iOS home screen that
   starts Slate OS when you ask, shows why it is waiting, and can be
   cancelled.  It needs `ldid` on the iPad (jailbreaks bring it), and
   its program is in the repository already built
   (`android/ios/native-launcher/`, which also says how it is built).

   ```bash
   # iOS, jailbroken, on the cable
   android/scripts/ios-standalone.sh hold               # nothing starts by itself from here on
   android/scripts/ios-standalone.sh launcher2-install
   android/scripts/ios-standalone.sh launcher2-test     # check, cancel and a dry run; nothing is handed over
   ```

   **With an untethered jailbreak, do `hold` first and leave it.**  iOS
   then starts jailbroken, the hand-over daemon of step 5 runs at every
   start of iOS, and only the `stay-in-ios` flag that `hold` sets keeps
   it from handing over each time.  The launcher does not read that
   flag: with it set, a start happens when you tap Launch and at no
   other time.  This is how the test iPad is set up.

**Every start, with the launcher** (seen on the test iPad: three of
three, 2026-12-06):

1. Switch the iPad on.  iOS starts; with an untether it is jailbroken
   already, otherwise Carbon -> Jailbreak first (with `hold` set).
2. Open **Slate Launcher**.  Four lines say whether Slate OS is
   installed, whether this iOS session can still start it (one start
   for each start of iOS), how busy iOS is, and the battery (no start
   below 10% unless charging).
3. Tap **Launch Slate OS** and keep the app open.  Soon after iOS has
   started it says "Waiting for iOS to settle" with a counter: a few
   minutes as a rule, 8 at most, and then it says why it gave up.
   **Cancel**, or leaving the app, withdraws the request as long as the
   loader has not run.
4. "Starting Slate OS", and the screen goes dark: **press Home once**,
   then leave it alone, as in step 4 below.  Android's home screen was
   there 55-60 s after the kernel started.

**Replacing the kernel alone** (Alpha 0.2), when the image has not
changed:

```bash
android/scripts/ios-standalone.sh kernel-install     # the installed kernel is kept on the computer and on the iPad first
android/scripts/ios-standalone.sh kernel-restore     # puts the kept one back (not yet exercised on the test iPad)
```

**Every start without the launcher** (Alpha 0.1's way; semi-untethered
jailbreak, `go` set):

1. Switch the iPad on (iOS starts).
2. Open **Carbon**, tap **Jailbreak**.
3. Wait, and leave the iPad alone.  The hand-over waits until iOS has
   finished its start-up work, and only then does the screen go dark:
   about a minute as a rule (55-195 s measured), **several minutes when
   iOS is busy** after a restart, and it gives up after 8.  Nothing on the
   screen says it is waiting.  Don't tap Jailbreak again and don't
   restart: a restart starts the wait over.
   The signal is the screen going **black at once, without dimming
   first**.  iOS's own auto-lock looks similar (it dims, then goes off)
   and is not the signal.  The rule that covers both: whenever the screen
   is black, **press Home once.**  The lock screen means it was
   auto-lock: unlock and go on waiting.  A screen that **stays black**
   after the press means the hand-over: Slate OS is starting.
4. **Leave it alone.**  The screen is black while the boot loader works
   (some seconds; it was not timed apart from the press).  Then **"Slate
   OS" with a bar and a line of text** (Alpha 0.2): the line names the
   step, and the longest one, "Reading the tablet's storage", takes six
   seconds with the bar standing still.  About 20 s after the splash
   appears Android's boot animation replaces it, and the launcher is
   there about 57 s after the kernel started.  Holding Power + Home in
   that time restarts into iOS and the start is lost; give it two minutes
   before deciding that it hangs.  (Alpha 0.1 draws nothing between the
   press and the animation, roughly half a minute.)

**When a start fails.**  Three things can go wrong before Slate OS runs,
and iOS is there after each:

- *The jailbreak's exploit fails*: iOS restarts while Carbon is working.
  Tap Jailbreak again.
- *The loader crashes iOS at the hand-over* (the screen goes black, then
  the Apple logo appears without a press): about one hand-over in seven
  on the test iPad (2 of 15).  Nothing is lost.  The hand-over's guard
  then keeps iOS for 10 minutes, counted from the tap, so a Jailbreak
  tapped straight away does nothing, however long you wait.  **Wait
  until 10 minutes have passed since the first tap, restart iOS, and tap
  Jailbreak again.**
- *The loader gives up without handing over* (the screen never goes
  black; its log `/var/log/cascadia-linux.log` on iOS says "failed to get
  kernel_base").  Seen in one iOS session, on both tries made in it: a
  session that had been jailbroken after the guard had kept iOS.  iOS
  goes on running.  Not investigated; **restart iOS and tap Jailbreak
  again**, which has started Slate OS every time the loader did not
  crash.

To stay in iOS instead: don't tap Jailbreak, or see RECOVERY.md section 2.

**Not in this release**: starting without a tap (a future milestone,
on hold: STANDALONE_INSTALL_PROPOSAL.md section 8; with an untether the
daemon could do it, and the release keeps it switched off), and keeping
what Android writes.

## C. What to expect

HARDWARE_SUPPORT.md has the table.  In short -- **works on the iPad**:
display, touch, Wi-Fi, sound (speaker), the buttons, battery level,
brightness, GPU-drawn applications, F-Droid and Aurora Store
applications that need no Google services, YouTube through NewPipe at
360p (default) and 480p.  **Does not exist**: cameras, Bluetooth,
microphone input, GPS (the hardware has none), hardware video decoding
(VIDEO_ACCELERATION.md), Google services, DRM video, suspend.  512 MB:
two or three applications at a time.
