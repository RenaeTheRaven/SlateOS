# Contributing to Slate OS

Thank you for looking. Slate OS is a small research project on old
hardware; careful reports from a second device are worth as much as code.

## Before you open an issue or a pull request

**Never include any of the following**, in code, logs, screenshots or
attachments. A contribution that contains them will be removed.

- Apple's firmware or software, in any form: boot loaders, kernel caches,
  device trees, IPSW contents, firmware for Wi-Fi, Bluetooth, touch or the
  GPU, or anything extracted from them.
- Keys for Apple's firmware, or instructions for obtaining them.
- Flash dumps or images, or files copied out of iOS.
- Other vendors' proprietary firmware.
- Your device's serial number, ECID or UDID; Wi-Fi network names,
  passwords or MAC addresses; API keys; anything else that is yours alone.
  Logs from the tablet contain several of these: read them before you
  paste them.
- Paid applications, APKs from mirrors, or ways around licensing, DRM,
  authentication or device certification.

## Where to put what

- A result from a device, or a bug: an issue. The two forms ask what the
  project needs to know, above all **where you saw it**: on the iPad or in
  the emulator.
- A security problem: [SECURITY.md](SECURITY.md), not a public issue.
- A change: a pull request against `main`. The template's checklist is the
  list above and the safety rules below.
- Alpha 0.1 is frozen at the tag `v0.1.0-alpha`. Fixes to it are welcome;
  new features go to `main` and, if experimental, under
  `android/experimental/`.

## What helps most

- **Results from another iPad.** Model, iOS version, what you ran, what
  happened. "It did not boot" with the kernel log is a good report.
- **Fixes with a test.** Say how you tested, and on what: the tablet, the
  emulator, or not at all.
- **Corrections to the documents**, especially where a step did not work
  as written.

Changes to the Linux port that are not specific to Slate OS (kernel
drivers, the boot chain, the GPU driver) belong in
[Project Cascadia](https://github.com/rzxvx/Project-Cascadia); Slate OS
picks them up through `UPSTREAM`.

## How the project states what works

The documents use four words, and contributions should too:

| word | meaning |
|---|---|
| **Verified** | seen on the iPad itself |
| **Emulator** | seen under QEMU, where the hardware is a stand-in |
| **Built** | in the image, never run |
| **Not done** | nothing exists for it |

Do not report something as working that you have not run. Timings from the
emulator are not performance measurements.

## Working on the code

1. `git clone`, then `./fetch-upstream.sh` (README.md, "Getting the source").
2. [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md) for the build; the
   emulator (`android/qemu/`) needs no iPad.
3. Keep experiments apart from the release: `android/experimental/`.
4. One change per commit, with a message that says what was observed, not
   only what was changed.
5. Record a change in behaviour in the document that describes it
   (`HARDWARE_SUPPORT.md`, `APP_COMPATIBILITY.md`, `INSTALL.md`, ...).

## Safety rules the project keeps

- Nothing writes to the iPad's flash from Slate OS. A change that would
  needs its own proposal and review first, with a tested way back.
- iOS is left in place. Changes to iOS go through iOS's own filesystem,
  are reversible, and are logged (`IOS_MODIFICATIONS.md` is the model).
- Android's application sandbox and permissions are not weakened to make
  an application start.

## Licence of contributions

By contributing you agree that your contribution is licensed under the
licence of the file you change, or for new files under the GNU General
Public License, version 2 ([NOTICE.md](NOTICE.md)). Add a
`Signed-off-by:` line to your commits (`git commit -s`) to state that you
have the right to submit it ([Developer Certificate of Origin](https://developercertificate.org/)).
