# The native Slate OS launcher for iOS

State 2026-12-06: **installed on the iPad beside the first launcher;
seen on the glass; its helper passes its dry-run cases there
(`launcher2-test`); three of three real starts from the flash, cable
out, the same day.** The
first launcher (`../launcher/`, a script behind an icon) stays installed
as the way back until this one is verified.

## What it is

One black screen (`SlateLauncher.app`, shown as "Slate Launcher"):

- the name, the edition, the version and the launcher's own version;
- four checks: Slate OS installed (with the kernel's date), this iOS
  session (one start for each start of iOS), iOS activity (the load a
  start waits for), battery (no start below 10% unless charging);
- **Launch Slate OS**;
- what is happening, in words, with a bar: waiting for iOS to settle and
  for how long at most, preparing, starting; or why nothing was started;
- **Cancel**, as long as the loader has not run. Leaving the app (Home,
  lock) while a start is pending cancels it too.

Nothing starts by itself. The `stay-in-ios` flag is not read or changed.

## The two halves

| file | on the iPad | runs as |
|---|---|---|
| `SlateLauncher.m`, `mini-uikit.h` | `/Applications/SlateLauncher.app/SlateLauncher` | the ordinary user |
| `slate-launch2` | `/usr/local/cascadia/slate-launch2` | root, started by launchd |
| `org.slateos.launch2.plist` | `/Library/LaunchDaemons/` | |

The app starts nothing. It writes a request into
`/var/mobile/Library/Slate` and shows the helper's answer:

| file | who writes | what |
|---|---|---|
| `launch2-request` | app | `check ID` or `launch ID` |
| `launch2-alive` | app | the time, twice a second while a start is pending (written whole, by rename) |
| `launch2-cancel` | app | `ID reason`: withdraws the request with that number, and no other |
| `launch2-status` | helper | `key=value` lines: state, detail, waited, load |

Every rule is in the helper (its header lists them). The request is a
word and a number; the helper takes nothing else from the app.

`/var/root/slate-handover/dry-run` (root's directory, made by the
computer) makes the helper do everything except run the loader.
`ios-standalone.sh launcher2-test` uses it.

## Building it on Linux

`build.sh OUTDIR` needs only clang and python3:

- `mini-uikit.h` declares the few classes and functions used, written by
  hand from the public documentation. No Apple SDK is read or shipped.
- clang writes one armv7 Mach-O object.
- `machlink.py` links that one object into an executable: no Mach-O
  linker for armv7 exists on Linux without fetching and building Apple's
  (LLVM's refuses the architecture). It binds every outside symbol by
  name at start-up ("flat lookup"), so it needs no table of which
  library exports what. It is not a general linker and stops at anything
  it does not know.
- The result is unsigned. The installer signs it on the iPad
  (`ldid -S`), as the jailbreak requires.

`prebuilt/SlateLauncher` is that result, kept beside its source so the
installer works without a compiler. Rebuild and replace it when the
source changes.

## Stand-in cases of the helper (computer, 2026-12-06)

| case | result |
|---|---|
| check, fresh iOS session | ready |
| check, loader already used | not ready, with the reason |
| launch, loader already used | refused, loader not run |
| launch while busy, Cancel after 3 s | cancelled, loader not run |
| launch while busy, the app stops answering | withdrawn after 10 s, loader not run |
| launch while calm, Cancel in the last 3 s | cancelled, loader not run |
| launch, switched off from the computer meanwhile | refused, loader not run |
| launch while calm, nobody cancels | loader run after 9 s |
| busy for longer than the patience | refused with the load, loader not run |
| busy, then calm | waiting, then settling, then the loader |
| dry-run flag set | everything, then "dry run", loader not run |

## Seen on the iPad (2026-12-06)

1. The program starts: the linker's output loads and binds on iOS 9.3.5.
2. The screen in portrait, as designed (the app's own picture).
3. launchd starts the helper quickly enough: a check is answered within
   the app's first seconds.
4. Cancel, leaving the app, and a full dry run, by the owner's taps.

5. Three real starts, cable out, each to Android's home screen.

6. The wait after a restart (85 s and 108 s), with its counter and
   explanation, and a Cancel during it followed by a second request.

Not yet: landscape; a refusal shown on the glass; a start below 20% battery.
