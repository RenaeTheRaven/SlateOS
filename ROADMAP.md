# Roadmap

What is next, what is open, and what is blocked. Dates are when a thing
was last tested on the iPad, not promises.

## Android edition

### Alpha 0.1 (2026-12-04; [ALPHA_0.1.md](ALPHA_0.1.md))

| item | state |
|---|---|
| Boot to the launcher from the computer's store | verified |
| Start without a computer, system image read from the iPad's flash | verified (2026-12-03); the Alpha 0.1 image and kernel started from the flash with the cable out in four of five tries on 2026-12-04 (boot completed 55-59 s after the kernel); the fifth: the loader crashed iOS, which restarted itself |
| Wi-Fi start reliability | the bus fault behind the failures is detected and repaired; verified with injected faults and eight restarts in a row (2026-12-04) |
| NewPipe at 360p and 480p | verified from the flash: 30 frames a second at both, no audio gap (2026-12-04) |
| Recovery of Android's data after a power cut | the launcher repairs the filesystem before mounting it; verified on the tablet with the disk cut under load (53 of 53 promised files whole), and with simulated cuts in the emulator (`android/storage/`). Damage beyond a journal replay: emulator only |
| Smaller, faster system image | a 64 KiB SquashFS block size read 44% less than 128 KiB in the application-switching test and took 22% less time (2026-12-04); installed on the tablet the same day |
| Battery use, charging, sleep and wake with the cable out | measured over 30 minutes (2026-12-04): video at 480p about 9 h from a full charge, idle about 14 h, asleep about 16 h; sleep and wake with the Power button work; charging from a computer's port works. A full discharge and a wall charger: not run |
| Services a Wi-Fi-only tablet does not need | removed or stopped where nothing depends on them (verified on the tablet); telephony's packages stay, because applications ask them questions |

### Alpha 0.2 (planned)

| item | state |
|---|---|
| Something on the screen from as early in the start as possible, so that a normal start can be told from a hang | investigated (ANDROID_DEVELOPMENT.md, 2026-12-04 evening); nothing built.  Today nothing is drawn between the Home press and Android's boot animation, roughly half a minute.  Plan: the Linux edition's splash program in the Android bundle from stage 2 (2.6 s after the kernel starts) with the launcher's real steps as its progress, and a Slate OS mark as the kernel's logo before it (0.5 s).  The loader's part before the kernel (about 10-15 s, to be measured) cannot be drawn on without changing the boot loader |
| Known issue: the loader refuses to hand over, "failed to get kernel_base" | seen in one iOS session on 2026-12-04, twice; not investigated.  Restarting iOS and applying the jailbreak again is the way out |
| The loader's crash at the hand-over (twice in about 18 runs) | the loader is Project Cascadia's; a retry that needs no second tap would have to live in the hand-over daemon, with its guards kept |

### Open, with a way forward

- **Bluetooth, cameras, sensors, rotation**: the kernel has the drivers;
  Android's HALs are not written.
- **Hardware-accelerated windows**: applications' ordinary windows are
  drawn on the CPU. `TextureView` and `SurfaceTexture` do not work.
- **Scheduling groups**: every application is scheduled as a foreground
  one on this kernel.
- **A second device**: nothing has been tried on any iPad but one.

### Blocked

- **Storage that survives without a computer.** Slate OS can read the
  iPad's flash and cannot write it. Writing safely needs a driver for the
  flash translation layer that iOS uses; none exists in the open, and a
  mistake destroys iOS's data. Everything known is in
  [STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md), written so that the
  work can resume when a supported way appears.
- **Hardware video decoding.** The decoder was identified on the tablet as
  an Imagination Technologies core (ID `0x03039bc7`, revision 3.0.7). It
  needs firmware. Apple's is not obtainable without decrypting Apple's
  kernel, which this project does not do. Whether any publicly available
  firmware and open driver fit this core has **not** been assessed
  ([VIDEO_ACCELERATION.md](VIDEO_ACCELERATION.md) sections 7 and 8).
  Software decoding stays.
- **Starting without a tap in iOS.** It would need an untethered
  jailbreak. Investigated no further and on hold
  ([STANDALONE_INSTALL_PROPOSAL.md](STANDALONE_INSTALL_PROPOSAL.md) section 8).
- **Replacing iOS altogether.** Depends on writable storage and on a boot
  chain that does not start in iOS. Neither exists.

## Linux edition

The shell's own plans are in [`ui/docs/`](ui/docs/): the current one is
`PLAN-v0.4.md` (the Slate Store, applications, the web runtime, the
assistant).

## Other devices

| device | what it would take |
|---|---|
| iPad mini 1 Wi-Fi (A5) | Cascadia's reference device, with more working there than on the iPad 2. Untested with Slate OS |
| other A5 devices | the Linux port first |
| A10 / A12 / A13 devices in Cascadia | 64-bit, a different GPU, a later Android: not this edition |

## Project

- A licence header on each of Slate OS's own source files.
- A build from a clean clone on a second machine (done on the first, from
  GitHub, 2026-12-04: everything but Apple's firmware step).
- Two builds of one commit compared byte for byte: the GPU driver is
  identical; of the Android image's 1395 files, 1393 are, and the other
  two carry the build date.
