# Prebuilt images without Apple's firmware: feasibility

A developer working on an iPhone 4S port suggested it: publish prebuilt
Android images that contain nothing of Apple's, and let a script on the
user's side add the firmware from the user's own device.

State: **assessment, 2026-12-05. Nothing was built, uploaded or
published.** Alpha 0.1 stays a source-only release.

## 1. Short answer

Feasible, in two steps of very different size.

| step | what is published | what the user still does | work needed |
|---|---|---|---|
| **A** | the Android system image and Android's ramdisk | builds the small part (kernel, boot files, GPU pack) with Cascadia as now | small: a licence bundle, a scan, checksums |
| **B** | also the kernel and the outer Linux, with no firmware in them | runs Cascadia's firmware step and a packer; no compiler | real: the boot files must take firmware from outside; needs tests on the iPad |

Step A removes the 250 GB, 40 GB download and 41-minute build that keep
most people out. Step B removes the rest of the building, not the
firmware step.

## 2. What is in each file today

| file | size | Apple's or Broadcom's in it? | other concerns |
|---|---|---|---|
| `system.sfs` (Android's `/system` and `/vendor`) | 252 MB | **no**: `/vendor/etc/sgx2d` holds only its README; no firmware files (listed 2026-12-05) | AOSP's licences; see 4 |
| `ramdisk.img` (Android's init) | 1.1 MB | no | |
| `kernelcache` (the Linux kernel with the outer Linux inside it) | 39 MB | **yes**: the GPU's firmware, the camera's, Wi-Fi and Bluetooth firmware, touch properties, this iPad's touch calibration | cannot be published as built |
| `devicetree` | 77 KB | derived from the device's own tree | not assessed for publication |
| the boot loader files | | Apple's, changed | never |
| the GPU pack | | computed from Apple's kernel | never |
| `data-seed.sfs` | | no, but **the owner's Wi-Fi network and key** | never; a published seed would have to be made on a machine that never joined a network, or left out (first start is then slower) |

The system image built here has `ro.build.user=slate` and the build
container's random host name; no personal value was seen in
`build.prop`. A full scan (the publication's `finalscan.py`, extended to
look inside the image) has not been run.

## 3. The firmware, and what a provisioning script can be

| piece | where it comes from today | on the user's side |
|---|---|---|
| Wi-Fi firmware and settings, Bluetooth patch | Cascadia's `firmware` step, from the IPSW for the user's device | the same step; it already exists and already runs on the user's computer |
| the GPU's firmware, the camera's | the same | the same |
| the patched boot loaders | the same | the same |
| the GPU pack | Cascadia's `dev gpu` | the same |
| touch calibration | read from the user's own device (`mtcal.sh`) | the same |

So the "device-local provisioning script" exists in substance: it is
upstream's firmware step, which takes the IPSW that Apple serves for the
device and leaves its output on the user's computer. Slate OS would add
only a **packer** that puts that output where a prebuilt expects it.

Limits kept:

- Slate OS does not ship, mirror or rewrite Cascadia's firmware step. It
  handles Apple's encrypted images with keys, and this project's rule is
  to leave that to upstream and out of its repository.
- No script here reads firmware out of a running iOS's memory or its
  kernel. That was never approved and is not proposed.
- Whether some pieces could simply be copied from the files of the
  user's own jailbroken iOS (the Wi-Fi firmware is the likely one) was
  **not checked**. It would be a convenience for that piece only.

## 4. Licences: what publishing binaries adds

Not legal advice; what the licences ask for, as read here.

- **AOSP (Apache-2.0 and others).** The image carries the collected
  notices (`/system/etc/NOTICE.html.gz`). Binaries of the GPL and LGPL
  parts need their source offered: the AOSP manifest at the exact tag,
  plus this repository's patches at the tag the image was built from.
  The image must name both.
- **The kernel (GPL-2.0), step B only.** A kernel binary needs its
  complete source from the publisher. Today the tree is completed from
  upstream at a pinned commit, which the publisher does not control.
  Publishing a kernel therefore means also publishing a source archive
  of the kernel tree as built (mainline plus the port's patches; the
  files with Apple's keys are not part of the kernel's source and stay
  out).
- **The outer Linux (Alpine packages), step B only.** Each package's
  licence; a list of packages and versions, and source for the GPL ones
  (Alpine publishes them; the list must pin versions).
- **Names.** An image is "AOSP 8.1 for the iPad 2", built with test
  keys, uncertified. The documents already say so; a download page must
  too.
- **Reproducibility helps**: two builds of one commit differ in 2 of
  1395 files (the build date). A user can check a download against
  their own build.

## 5. Step B: what would have to change

The firmware is inside the kernel file because the outer Linux is, and
the drivers ask for it at start. To publish that file, firmware has to
come from outside it:

- **The loader's ramdisk slot.** The installation already carries a
  4 KB placeholder `ramdisk`, and the kernel is built to accept an extra
  archive there. If the boot loader passes a larger one through, a
  firmware archive made by the packer could ride there, and the kernel
  would unpack it over the built-in system before any driver asks.
  **Not tested**; it is the first thing to try, on the cable, where a
  failure costs nothing.
- **Or late loading**: firmware as a file beside the store, the drivers
  bound after it is found. The GPU and Wi-Fi drivers would need to
  start later or be re-bound. More change, more to test.
- The device tree and the boot loaders stay the user's own product in
  either case.

## 6. Recommendation

1. Step A for Alpha 0.2: the system image and Android's ramdisk as
   release assets, with checksums, the source references of section 4,
   and a scan of the image's contents before upload. No seed.
2. Try the ramdisk slot on the cable; decide step B on the result.
3. Tell the 4S developer the split that works here: everything from
   AOSP is publishable; everything that touches Apple's images stays
   with upstream's tool on the user's side.

Every upload is a publication and needs the owner's approval, as before.

## 7. 2026-12-06: the scan and the Mesa notice

- `android/scripts/image-scan.py SYSTEM RAMDISK --private FILE` reads
  every file of both images, and everything packed inside APKs, JARs,
  ZIPs and gzip files, for firmware markers, firmware-like names and
  personal strings. The Alpha 0.2 image in the store: 1,419 files,
  15,604 objects, none unreadable, **clean**.
- Mesa's notices were missing from the image (section 4).
  `android/gpu/notice.sh` now writes them, the build fails without
  them, and a rebuilt image has `/vendor/etc/NOTICE.mesa.txt`.
- Before anything is given away: run the scan on the exact files, and
  see the notice inside them. Nothing has been published.

