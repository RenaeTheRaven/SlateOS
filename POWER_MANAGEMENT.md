# Power management (Android edition)

Why a tablet left asleep in Android is empty by morning, what the kernel
and Android do and do not do about power, and what could be done.

State: **investigated and measured on the iPad, 2026-12-05.** Sections 1
to 3 are from the source, the kernel's configuration and the
measurements of 2026-12-04; section 4 has the probe run on the tablet.
**Section 7 has the first change: the GPU is powered down when nothing
uses it** (tested on the iPad from the cable; not yet installed on its
flash, and its saving not yet measured with the cable out).
**Section 8 has the second: a slower SoC performance state while the
screen is dark**, what the display controller's gate is, and why the
touch driver must not be unbound.
**Section 9 (2026-12-06) has both changes run on the iPad from the
cable, and the first measurement with the cable out: 378 mA as Alpha
0.2 runs, 275 mA with both changes, and about 150 mA more waiting in
the panel, which cannot yet be switched back on.** Neither change is
installed on the iPad's flash yet.

**The result in one line: asleep, the hardware draws about 406 mA with
the processors idle and nothing of Android running. It is not Android,
not wake locks and not Wi-Fi; it is hardware that nothing switches off.**

## 1. What happened

The owner left the iPad locked in Android overnight, off the charger. It
was flat in the morning.

That is what the one measurement predicts (ANDROID_DEVELOPMENT.md,
2026-12-04 14:00; `ipad-runs/20261204-alpha/battery-sleep-wake-summary.txt`):

| state | battery current | power | a full 6611 mAh lasts |
|---|---|---|---|
| NewPipe 480p, screen on | 708 mA | 2.9 W | about 9 h |
| screen on, idle | 466 mA | 1.9 W | about 14 h |
| **asleep** (Power pressed) | **410 mA** | **1.7 W** | **about 16 h** |

Asleep saves 56 mA of 466. It is not sleep; it is the backlight off. From
anything less than a full charge, a night is enough.

For scale: Cascadia's own note for the iPad mini under plain Linux
(`devices/a5/docs/research/p105-backlight.md`) has 230 mA with the
backlight at 0. Another board and a smaller panel, so not a comparison to
lean on, but it suggests that a good part of the 410 mA is not the
hardware's floor.

Not known: whether Android shut the tablet down in an orderly way at the
end (Android does that at 0%, and the kernel has the PMU's power-off) or
the PMU cut it off. Started on its own, Android's data is in memory, so
no log of the night exists.

## 2. What "asleep" does today

| layer | on the Power button | source |
|---|---|---|
| Android framework | goes to sleep (`mWakefulness=Asleep`), stops drawing, asks the kernel to suspend | stock |
| lights HAL | backlight to 0 | `android/device/slate/k93/lights/lights.c` |
| hwcomposer | stops composing, clears the framebuffer; vsync thread waits | `hwcomposer.cpp`, `k93_set_power_mode` |
| power HAL | nothing (`power.default`) | `device.mk` |
| kernel | **nothing**: the suspend request has nowhere to go | `# CONFIG_SUSPEND is not set` |
| LCD panel and its controller | keep scanning a black picture | no driver controls them |
| GPU | Alpha 0.2 as installed: stays powered, firmware running. With section 7's change: powered down unless a program has it open | `apple_sgx_hw.c` |
| Wi-Fi | stays associated; the overlay forbids the radio to doze (written for the store on the cable) | `overlay/.../config.xml` |
| CPU | both cores stay online at 1 GHz; idle works (see 3) | |

## 3. The kernel, item by item

| item | state | detail |
|---|---|---|
| CPU idle | **works** | CPU0 waits in WFI; CPU1 is powered off by the SoC's power manager whenever it idles and comes back through reset (`arch/arm/mach-apple/platsmp.c`). The tick is the interrupt controller's 24 MHz timer, tickless when idle (`NO_HZ_IDLE`), so nothing spins. The tablet's log confirms it: "AIC-TIMER: PASS", and the polling fallback's "no pmu-timer node" |
| CPU frequency | **none** | `CONFIG_CPU_FREQ` is on, but the device tree has no operating points and there is no driver for the A5's clocks: 1 GHz always |
| suspend to RAM | **off, and no path known** | switched off on purpose in Cascadia's configuration. A real suspend needs a way back in through the boot chain; none is known for Linux on this SoC, and it was not looked for |
| suspend to idle (`s2idle`) | **possible in principle, not built** | it needs no firmware: tasks are frozen, drivers are asked to suspend, the cores idle, an interrupt wakes it. The buttons are GPIO interrupts and would have to be marked as wake-up sources. But see the next row |
| drivers' suspend hooks | **none** | not one of the port's drivers (display, GPU, Wi-Fi's SDIO host, audio, touch, USB, flash) has suspend or runtime-PM callbacks. So `s2idle` today would stop the software and leave every device on |
| clock and power gates | partly | the power manager's gates are driven for what has drivers; Cascadia's notes say the display controller has no gate register that was found (`p105-pmgr-gates.md`) |
| wake locks | **not applicable** | with no suspend in the kernel there is no `/sys/power/wake_lock` and nothing to block. Android's wake locks cannot be the cause of the drain; they only show who is working |
| power-off | works | the PMU's sequence is in the kernel (`apple-pmu-i2c.c`) |
| the emulator | has no suspend either | on purpose: with it, Android suspended the emulated machine for good (2026-12-02) |

## 4. Where the current goes

### Measured (2026-12-05, 17:05-17:27, `ipad-runs/20261205-power/power-probe-1.txt`)

Android started from the iPad's flash, cable out, battery 48 to 46%,
four minutes a phase, the gauge read every 5 s (48 readings a phase):

| phase | average | change | processors busy |
|---|---|---|---|
| 1 screen on, idle (backlight 818) | 455 mA | | 0.4% |
| 2 asleep (Power) | 436 mA | -19 mA | 0.4% |
| 3 asleep, Wi-Fi off | 406 mA | -30 mA | 0.3% |
| 4 asleep, Wi-Fi off, CPU1 offline | 406 mA | 0 | 0.7% |
| 5 asleep, Wi-Fi off, CPU1 offline, all of Android's processes stopped | 406 mA | 0 | 0.6% |

At 3.79 V, 406 mA is 1.5 W.

What it settles:

- **Android is not the cause.** With every Android process stopped the
  current is the same to the milliampere. Awake or asleep, the two cores
  are more than 99% idle.
- **Wake locks are not the cause**: none was held, awake or asleep
  (`Wake Locks: size=0`), and there is no suspend for one to block.
  Android's own idle mode had not engaged (`mState=ACTIVE`) four minutes
  into sleep; it would change nothing here.
- **Wi-Fi costs 30 mA** connected and idle (its power save is on), 7% of
  the total.
- **The backlight at this setting costs 19 mA.**
- **CPU1 costs nothing** when idle: the power-down idle works.
- **Suspend-to-idle would save nothing** as the drivers stand: it does
  what phase 5 did.
- **About 406 mA is left**, drawn by hardware while the processors wait:
  the display controller and panel, the GPU, the SoC's clocks at full
  rate, memory, and whatever else stays powered. The probe cannot split
  that; doing so means switching blocks off one at a time, which needs
  driver work for each.

Phase 5 cost Android its session: after its processes were continued,
its system server restarted in a loop, because the keystore service was
no longer registered with the service manager (which, by its process
number, had been restarted). `setprop ctl.restart keystore` ended the
loop and Android came back, Wi-Fi reconnected. Why the service manager
restarted was not established; the kernel log had wrapped. The phase is
now off unless asked for (`STOP_ANDROID=1`).

### The candidates as they stood before the run

| candidate | why suspected | how to tell |
|---|---|---|
| the LCD panel and controller | still driven; only the lamp is off | no switch exists; would show as the floor that nothing below removes |
| Android still working | asleep it still runs services, alarms, Wi-Fi scans every 60 s; nothing freezes it | the processors' busy time while asleep; stop Android's processes and read the gauge |
| Wi-Fi | associated, not allowed to doze | Wi-Fi off, read the gauge |
| the GPU | powered since boot | needs a driver change to power it down; not in the first probe |
| CPU1 | powered down when idle, so probably little | take it offline, read the gauge |
| 1 GHz with no scaling | costs when busy, little in WFI | follows from the busy time |

`android/power/power-probe.sh` does the four that need no kernel change,
one per phase, with the cable out (section 6).

Stopping Android's processes is also the ceiling for `s2idle` as the
drivers stand: it is what `s2idle` would do. If that phase saves little,
`s2idle` is not worth building before the drivers can switch things off.

## 5. What could be done, cheapest first

None of this is built. Each line says what it would cost the user.

1. **Wi-Fi off while asleep** (when the store is on the flash): 30 mA,
   measured. Worth about an hour in sixteen; not a fix. CPU1 offline:
   nothing, measured.
2. **Do not stay asleep for long on the battery**: after a set time
   asleep with no charger, power off, or restart into iOS, which sleeps
   properly and from which Slate OS is started anyway. Cost: Android's
   session ends (started on its own, its data is in memory and is lost
   either way when the battery runs out). This is the only item that
   makes "left overnight" safe without new driver work. **The owner's
   choice**: off, power off, or back to iOS, and after how long.
3. **Check the end of a discharge**: that Android's low-battery shutdown
   powers the tablet off cleanly. One supervised run.
4. **Find the 406 mA.** One block at a time on the tablet. The GPU is
   done (section 7: roughly 70 mA of it). The panel's link, the panel's
   supply and the unused ports' clocks were tried by hand and gave
   nothing measurable. What is left to try: the SoC's clock rates, the
   display controller itself, the USB block with the cable out, the
   audio path (which must not simply be gated: that froze the tablet).
5. **`s2idle`**: measured to be worth nothing until item 4 has given the
   drivers something to switch off. Not before.
6. **True suspend**: needs a way back in through the boot chain. Not
   known, not planned.

## 6. The probe

With the iPad in Android on the cable:

```
scp android/power/power-probe.sh root@10.55.0.2:/root/
ssh root@10.55.0.2 'nohup /root/power-probe.sh 240 >/dev/null 2>&1 &'
```

then pull the cable, leave the tablet alone for 22 minutes (the screen
goes dark by itself after the first phase and comes back at the end),
plug in, and read `/run/slate-power-probe.txt`. Phases: screen on;
asleep; Wi-Fi off; CPU1 offline; and, only if asked for, Android's
processes stopped. Each gives
the average current, the processors' busy share, the busiest interrupts
and Android's busiest processes; before and during sleep it records
Android's wake locks and idle state.

Run once, on 2026-12-05 (section 4). The fifth phase is now off by
default, because Android did not survive it.

## 7. The GPU, and what else was tried (2026-12-05, evening)

Record: `ipad-runs/20261205-power/gpu-idle-results.txt`.

### The change

`apple_sgx` (the GPU's driver) now powers the GPU down when no program
has it open, and starts it again at the next open:

- `apple_sgx.idle_off_ms=N` (kernel command line, or
  `/sys/module/apple_sgx/parameters/idle_off_ms`): N milliseconds after
  the last user closes the device, the firmware is told to stop, the
  interrupt is masked and the GPU's two power gates are released. 0
  means never, and is the default; the Android edition's command line
  sets 3000 (`devices/a5/cascadia`). The Linux edition is unchanged.
- The next open powers the gates, loads and starts the firmware again
  (about a tenth of a second) before the program gets its handle.
- `apple_sgx.clock_mode=2` lets the GPU gate its own clocks while it is
  powered and idle, in place of forcing them on. The Android edition
  now sets it too. It takes effect at each start of the firmware.
- `/sys/kernel/debug/apple-sgx/regs` says "powered down" and reads no
  register while it is down (a read of an unpowered GPU hangs the bus).

On Android nothing holds the GPU while the launcher, Settings or a
video is in front: the screen is composed in software and the video
decoder is software. A game or anything else using OpenGL holds it.

### Tested on the iPad (kernel started from the cable, Android on the computer's store)

| test | result |
|---|---|
| after boot | powered down at 4.5 s; Android started with no crash |
| a game opened and closed 10 times | powered up at each open, down 3 s after each close; frames drawn every time; no driver error, no crash |
| 10 sleep/wake cycles with the game in front | frames drawn again after every wake |
| 480p video after 10 more sleep/wake cycles | 30.3 frames a second, none dropped, no audio underrun (as before the change) |
| frame rate of the game, clocks forced on / automatic | 29.5 / 29.3 a second (the same); picture correct in both |

Not yet tested: touch after waking (the owner's hands), a start from
the flash with this kernel, and the kernel built with `clock_mode=2`
as its default (the mode itself was tested by switching it on the
running tablet).

### Measured

All with the cable in, where the gauge shows the charging current and
one 15-second window wanders by 30 mA; so these are sizes, not figures.
The before-and-after run with the cable out is still to do.

| change | saving |
|---|---|
| GPU powered down, against Alpha 0.2 as installed (powered, clocks forced on) | about 70 mA (rounds of 43 to 112) |
| GPU powered down, against powered with automatic clock gating | about 30 mA (two runs: 29 and 32) |
| automatic clock gating alone, GPU powered | about 50 mA |
| the firmware's own "idle" command | 0 |
| the stream to the panel stopped, asleep | 0 |
| the panel link's clock stopped as well | not separable from noise (+17) |
| the panel held in reset with its supply off | 0 |
| clocks of the unused ports (UART1, 2, 4, 6, DWI) off | 0 |

So of the 406 mA, the GPU was about 70, and the panel side with the
lamp off is not where the rest is.

### Limits and things learned

- **A game left in front when the tablet sleeps keeps the GPU
  powered**: it keeps the device open. With automatic clock gating that
  costs about 30 mA, not 70. Powering down under a program that still
  holds a context would need its state saved and restored; not built.
- **UART5 is the battery gauge's line.** With its clock gated the gauge
  stops answering. It must stay on.
- **Gating the audio block froze the tablet** (earlier the same day).
- The panel came back after its supply was switched off and on by hand
  (by the display controller's state; whether the picture was back on
  the glass is for the owner to confirm). Since it saved nothing,
  nothing was built on it.
- **Wi-Fi**: the radio's own power save is on. Android's setting "keep
  Wi-Fi on during sleep: never", with a 15-second delay, did not switch
  Wi-Fi off in a minute asleep with the cable in; why was not
  established, and it was not tried on the battery. Wi-Fi off asleep is
  worth 30 mA (section 4) and would have to be done by Slate OS's own
  script if wanted, and only when the store is on the flash.
- **CPU idle**: as in section 3, working; no deeper state is known for
  this SoC under Linux, and section 4 shows the processors are not
  where the current goes.

## 8. Standby: the performance state, the display controller, the touch driver (2026-12-05, night)

Record: `ipad-runs/20261205-power/gpu-idle-results.txt` (second half),
`pmgr-dump-android-awake.txt`.

### What "standby" is here

There is still no suspend. The kernel learns of sleep from one event
only: the backlight going to 0, and coming back. `apple-pmu-wled` (the
backlight's driver) now carries a standby hook on that event, with one
bit per saving so that each can be switched and measured alone:

- `apple_pmu_wled.standby` (command line, or
  `/sys/module/apple_pmu_wled/parameters/standby`): bit 0 = the SoC's
  performance state. 0, the default, does nothing; the Android edition
  sets 1.
- The state found when the screen goes dark is put back **before** the
  backlight is lit, so nothing visible runs in the slow state.

### Bit 0: the performance state

The boot loader programs a table of performance states in the power
manager (`0x3f100200`, sixteen bytes a state) and leaves state 2
selected (`0x3f100300`). The device tree names 2 to 5 as the media
states and 5 as `firmware-p-perf-state`.

Found by switching it on the running tablet:

- The state sets five clock dividers: the GPU's two clocks, HPERF-RT,
  UPERF and one more (`+0x040`). In state 5 the GPU's clock is divided
  by 31 instead of 1.
- It does **not** change the processor's speed (a shell loop takes the
  same time in states 2 to 6). The A5 here has no frequency scaling
  through this table.
- In state 5 the display kept scanning, the battery gauge answered, the
  network over USB answered.
- **Saving: about 16 mA** (cable in; two runs, 15 and 16; the second
  with rounds of 14 to 19).

Not yet tested, and to be tested before this is installed: audio
playing with the screen dark; a program starting the GPU while dark.

### The display controller

- Two of the power manager's unnamed registers, `0x3f101064` and
  `0x3f10105c`, gate the display controller's block at `0x39200000`:
  with either off, its scan position reads the dead-bus value; put back,
  it scans again. `0x3f101054` and `0x3f101044` do not affect it.
- The panel link stopped and both gates off: **about 10 mA** (rounds of
  8 to 13). The panel in reset with its supply off: **about 10 mA**.
- Not built into the kernel. Two things stand before it: nobody has yet
  looked at the glass after the controller was gated and brought back,
  and the GPU driver's vsync wait reads the controller's position, so
  the order on waking has to be right.

### The touch driver cannot be unbound (and why the session was lost)

To measure the digitizer's cost its driver was unbound through sysfs and
bound again. The bind failed, and minutes later Android could not be
stopped: a processor was looping in the kernel.

The cause, from the source (`apple-z2.c`, upstream's):

1. The driver had no `remove`. Its control device (`/dev/hx-touch`, a
   misc device) lives inside memory that is freed automatically when the
   driver is unbound, so the unbind freed it while it was still
   registered and still on the kernel's list of misc devices.
2. The bind got the same memory back, failed because the name
   `hx-touch` still existed, and had by then re-initialised the list
   node in place: the list now pointed at itself.
3. The next open of any misc device (Android's binder, for one) walked
   that list for ever with the list's lock held.

Fixed in the driver: the control device is deregistered when the driver
goes, and the driver can no longer be unbound by hand
(`suppress_bind_attrs`). The digitizer's real off switch is the one the
driver always had: closing `/dev/hx-touch` (ending `z2-boot`) puts it in
reset and switches its clock and both supplies off; running `z2-boot`
again brings it back. That is how its cost will be measured, by hand
first.

### USB

Stopping the USB controller's clocks for 8 seconds with the cable in
and a session up lost the link for good (the tablet had to be reset).
Upstream found the same for the controller's own power-down. USB power
saving therefore needs the new-session path the driver already has for
a returning cable, driven from the charger's cable-detect; not built.

### Where the 406 mA stands

| | saving | state |
|---|---|---|
| GPU powered down when idle | about 70 mA | built, tested on the cable |
| performance state 5 while dark | about 16 mA | built, not yet run (run and measured on 2026-12-06: section 9) |
| display controller and panel link | about 10 mA | by hand only |
| panel supply | about 10 mA | by hand only |
| Wi-Fi off | 30 mA | by hand only (section 4) |
| touch controller, USB, the rest | not measured | |

All but the Wi-Fi figure are cable-in sizes. The run with the cable out
(`android/power/standby-probe.sh`, written, never yet run to the end)
is still owed.

## 9. The cable test and the first cable-out measurement (2026-12-06)

Records: `ipad-runs/20261206-cable-test/` (`cycle-25.log`, `dark.log`,
`standby-probe.txt`, kernel logs kept private). Kernel bundle
`4da5bc1b`, started from the computer into memory; the iPad's flash
still holds the Alpha 0.2 kernel of 2026-12-04.

### What was run, with Android up and the cable in

| test | result |
|---|---|
| touch driver | `bind` and `unbind` are gone from `/sys/bus/spi/drivers/apple-z2/`; the digitizer starts as before |
| 25 sleep/wake cycles | 25 of 25: dark = backlight 0, performance state 5, GPU powered down; awake = backlight back, state 2. No kernel warning |
| a tone played while dark | plays (3.27 s for the 3 s file, 3.16 s awake) |
| the GPU opened while dark | starts in 0.02 s, powers down again after its 3 s idle time, three times |
| 480p video after the 25 cycles | 30.1 frames a second, none dropped, no audio underrun |
| the digitizer off and on (ending `z2-boot`, starting it again) | 6 of 6 rounds: `READY` each time, no kernel warning |
| touch afterwards | 2,759 input events and 435 interrupts in a 20 s window. In an earlier 30 s window, straight after the cycles, there were none; I do not know whether the glass was touched then |

The digitizer's off and on through its helper is the supported way; the
driver's unbind stays removed.

### Cable out: what each block costs

`android/power/standby-probe.sh`, 100 s a phase, 20 gauge readings
each, Android stopped, backlight 0, battery 99 to 100 %.

| phase | current | against |
|---|---|---|
| 1 GPU powered, clocks forced on (Alpha 0.2 as installed) | **378 mA** | |
| 2 GPU powered, clocks gating themselves | 327 mA | 51 less |
| 3 GPU powered down | 300 mA | 78 less than phase 1 |
| 4 phase 3 + performance state 5 | **275 mA** | 25 less than phase 3 |
| 5 phase 3 + the panel link stopped | 273 mA | 27 less than phase 3 |
| 6 phase 3 + the panel in reset, its supply off | 143 mA | **157 less** than phase 3 |
| 7 Wi-Fi controller unbound | 150 mA | see below |
| 8 Bluetooth blocked | 151 mA | see below |
| 9 unused ports' clocks off | 151 mA | see below |
| 10 "base again" | 151 mA | **not 300: the panel had not come back** |
| 11 state 5, panel off, Wi-Fi, Bluetooth, ports together | **114 mA** | |

What the numbers say:

- **The two changes in the new kernel are worth about 103 mA** (378 to
  275), a little over a quarter. The cable-in estimates were 70 and 16.
- **The panel is the largest single consumer left: about 150 mA** with
  its backlight already off.
- Wi-Fi (idle, not connected), Bluetooth and the unused ports' clocks
  made no measurable difference against the 151 mA they were measured
  on.
- With everything tried, 114 mA remain.

### The panel did not come back

Phase 6 switches the panel off by hand and then on again. After it the
current stayed at 151 mA instead of returning to 300, and at the end of
the run **the screen stayed black**: the owner waited 25 minutes for a
picture that the script's header promises and that never came. The
registers read as before the run and the kernel logged nothing; a
restart brought the picture back.

So the hand sequence (supply and reset lines, sleep-out, display-on,
link on) is not enough to start this panel after its supply was cut.
What the boot loader sends at power-on is more than that.

Consequences:

- Phases 7 to 11 were measured with the panel off. They are valid
  against each other, not against phase 3.
- Panel power-off does not go into the driver until switching it on
  again is understood and shown to work on the cable, many times. Until
  then the 150 mA stay.
- The probe now needs a warning for whoever holds the tablet: after it,
  the screen may stay black until a restart. (Its phase 12, the USB
  core's clocks, is off unless asked for: it loses the link.)

### Where this leaves standby

| | current asleep, cable out, Android stopped |
|---|---|
| Alpha 0.2 as installed | 378 mA |
| the new kernel (GPU down when idle, state 5 while dark) | 275 mA |
| the same with the panel off, if that can be made safe | about 120 mA |
| everything tried so far | 114 mA |

Not measured: any of this with Android running asleep (the store is on
the computer, so Android cannot outlive the cable in this setup). That
needs the new kernel on the iPad's flash, which is the owner's decision.

## 10. Standby with the installed kernel, a whole session from the flash (2026-12-06)

The first standby figure for a real session: Slate OS started from the
launcher icon with the cable out, Android running and asleep, Wi-Fi
connected, nothing stopped by hand. Kernel: bundle 4da5bc1b, as
installed (`apple_pmu_wled.standby=1`, GPU idle power-down 3 s). A logger
on the tablet read the gauge every 10 s into memory and changed nothing.
Record: `ipad-runs/20261206-standby-installed-kernel/`.

| | |
|---|---|
| cable out | 10:37:45 to 11:06:31, **28.8 minutes** (each end known to 10 s, from the charger's own flag) |
| screen | dark from the first sample after the unplug to the end |
| current, all 168 dark samples | **mean 296 mA**, median 276 mA |
| quiet samples (118 of them, at or under 300 mA) | mean 277 mA, lowest 274 mA |
| busy samples (50, above 300 mA) | 302 to 360 mA, most near 354 mA, in runs of 10 s to 2 minutes all through the half hour |
| by five minutes | 293, 312, 286, 303, 289, 299 mA |
| battery level | 100% at both ends; 4.163 V to 4.107 V |
| kernel warnings | 0 |
| standby counter | 1: the performance state was set once and stayed |

What it says:

- The floor of a real session, 274 to 277 mA, is the 275 mA of this
  morning's hand measurement with Android stopped. Android asleep adds
  nothing to the floor.
- The mean is 20 mA above the floor because something is awake about
  a third of the time, at about 78 mA more. What wakes was not looked
  for in this run (Android's own housekeeping, Wi-Fi and the logger
  itself are the candidates). Android had not reached its deep idle
  state: half an hour is too short for that.
- Against the earlier figures on this iPad, all asleep with the cable
  out: about 406 mA with Alpha 0.1's kernel, 378 mA measured this
  morning with Alpha 0.2's splash kernel's settings (Android stopped),
  **296 mA now**.
- As arithmetic only, not a measurement: the gauge gives the battery
  6,308 mAh when full, so 296 mA is about 21 hours of standby from full,
  against about 15.5 hours at 406 mA.
- The gauge's charge counter went up by 10 mAh while the battery was
  being drained, so it is not usable for a half-hour run; the figures
  above are from the current readings alone.
- The panel was not switched off (nothing in the kernel does that). By
  this morning's hand experiment it is about 150 mA of what remains.

