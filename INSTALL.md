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
4. **The screen stays black after the Home press** until Android's boot
   animation: the kernel starts without text on the screen in this
   release.  Roughly half a minute (the loader reads a 38 MB kernel, and
   Android's own start begins 12 s after the kernel's; the whole of it
   was not timed).  Then the launcher: about 40 s after the kernel, 96 s
   the first time a new system image starts.  **Do not restart the iPad
   in that time**; give it two minutes before deciding that it hangs.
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
   instead (`slate-android status` says which); pull the cable before
   Home, or stop the store, to see the flash start.  If it does:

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

**Every start from then on:**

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
4. **Leave it alone.**  Nothing is drawn until Android's boot animation,
   roughly half a minute after the Home press (this release's kernel
   starts without text; a boot splash is planned for Alpha 0.2).  The
   launcher is there about 70 s after the press.  Holding Power + Home in
   that time restarts into iOS and the start is lost; give it two minutes
   before deciding that it hangs.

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

**Not in this release**: starting without the tap (a future milestone,
on hold: STANDALONE_INSTALL_PROPOSAL.md section 8; nothing of it is
installed), and keeping what Android writes.

## C. What to expect

HARDWARE_SUPPORT.md has the table.  In short -- **works on the iPad**:
display, touch, Wi-Fi, sound (speaker), the buttons, battery level,
brightness, GPU-drawn applications, F-Droid and Aurora Store
applications that need no Google services, YouTube through NewPipe at
360p (default) and 480p.  **Does not exist**: cameras, Bluetooth,
microphone input, GPS (the hardware has none), hardware video decoding
(VIDEO_ACCELERATION.md), Google services, DRM video, suspend.  512 MB:
two or three applications at a time.
