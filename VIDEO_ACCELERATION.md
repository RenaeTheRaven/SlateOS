# Hardware video decoding on the iPad 2 (A5): investigation, 2026-12-04

The owner's request: investigate hardware H.264 decoding on the A5 (Apple
states 1080p at 30 frames a second), existing open-source drivers, whether
the decoder can sit under Android's MediaCodec, GPU-assisted colour
conversion / scaling / composition, and benchmarks at 480p, 720p and 1080p
-- keeping the software decoder as the fallback.

**Result in one paragraph.**  The decoder is in the chip and iOS uses it;
Slate OS does not, and nothing in Alpha 0.1 changes that.  There is no
existing driver for Apple's integration of it, in Linux or anywhere
public.  There is open-source reference code for the same family of
Imagination decoders, which makes a driver conceivable, but it needs the
decoder's firmware, and the only copy for this chip is Apple's.  The
owner first put that off limits and then, the same day, approved
investigating its use from their own iPad **without bypassing encryption
and without redistributing it**: section 7 is that investigation, and its
result is that the firmware's only copy at rest on the iPad is inside the
encrypted kernel file, so those two conditions cannot both be met by
reading it from there.  The software decoder stays as it is: 480p plays at full rate, 720p at half, 1080p not at all.  GPU colour
conversion would not help today, for a measured reason given below.
Nothing here was built or changed on the tablet except running the
benchmarks.

Each statement below says what it rests on: **read** (from this iPad or
its device tree), **measured** (on this iPad today), **public** (a source
on the web, linked), or **inferred**.

## 1. What is in the chip

Read from Apple's device tree for this iPad (iOS 8.4.1's, as dumped by the
port: `devices/a5/build/k93/firmware-12H321/adt.txt`):

| node | what it says |
|---|---|
| `arm-io/vxd` | `compatible = "vxd,s5l8940x", "vxd,s5l8920x"`, `vxd-version = 2`, **`h264-playback-level = 41`** (H.264 level 4.1: 1080p at 30), one interrupt (50), a 1 MiB register window at `arm-io + 0x08100000`, its own clock and power gate |
| `arm-io/vxe` | the encoder |
| `arm-io/scaler0`, `scaler1` | two hardware scalers / colour converters |
| `arm-io/jpeg` | a JPEG block |
| `arm-io/dart-nrt` | the IOMMU these blocks do their memory access through |

So Apple's 1080p30 figure matches the device tree (read).  The name says
the block is one of Imagination's VXD ("MSVDX") decoders, and the second
compatible string says the same driver served the iPhone 3GS's chip.
Public lists give the A4's as a VXD375 and put the A5 in the same family
without a model number
([Wikipedia, PowerVR](https://en.wikipedia.org/wiki/PowerVR)); which exact
core revision the A5 carries is **not confirmed**.

Under Slate OS the block is not powered: the kernel has no driver for
`vxd`, `scaler*` or `dart-nrt`, and nothing touches them (read:
`HARDWARE_SUPPORT.md`).

## 2. Open-source support that exists

| | what it is | use here |
|---|---|---|
| Apple's `vxd` on A4/A5 | **nothing public**: no Linux driver, no published reverse engineering of iOS's driver was found | -- |
| Intel's `psb_video` ([AOSP: hardware/intel/img/psb_video](https://android.googlesource.com/platform/hardware/intel/img/psb_video/+/a805f1c63455a00883e066119fb0c5d533d3a116/src/pnw_H264.c)) | a VA-API driver for Imagination's MSVDX decoders on Intel's Atom phones and tablets, MIT-style licence, copyright Intel and Imagination.  Its H.264 part builds the register values and command buffers the decoder's firmware takes (sequence and picture parameters, reference lists, quantiser tables, slice headers), up to 1920x1088 High profile | the closest thing to documentation of how this decoder family is driven.  It talks to Intel's kernel driver and Intel's build of the firmware, neither of which is Apple's |
| a 2011 driver for "VXD375/385 and VXE250/285" announced on the libva list ([archive](https://lists.freedesktop.org/archives/libva/2011-August/001373.html)) | same family, named for the very core the A4 has | the page could not be fetched today (403): its content is unverified |
| TI / Imagination `vxd-dec` ([linux-media, 2021](https://lore.kernel.org/linux-media/YR0bHiKzSa5hXhVj@kroah.com/T/)) | a V4L2 decoder for the later D5520 core, posted for staging | a different generation: useful as the shape of a V4L2 driver, not for registers |
| Asahi's AVD driver ([Phoronix](https://www.phoronix.com/news/Apple-Video-Decode-AVD-Linux)) | Apple's own decoder in M1 and later | unrelated hardware |

## 3. What a driver would take

1. **Power and clock**: the block's gate in the power manager.  The port
   already drives such gates for other blocks.  Small.
2. **The IOMMU** (`dart-nrt`): the decoder reads the bitstream and writes
   pictures through it.  The port studied the same kind of IOMMU for the
   camera's processor (`devices/a5/docs/research/k93-camera.md`).  Medium.
3. **The decoder core**: load firmware into the block's own processor,
   then feed it messages per picture and per slice and take interrupts
   back.  `psb_video` shows the messages for Intel's integration; whether
   Apple's firmware takes the same ones is unknown.  Large, and the part
   with no public precedent.
4. **The firmware itself.**  It exists only inside iOS's driver for this
   chip.  **This is the blocker that is not engineering**: see section 7
   for where it is, what the owner approved, and what remains closed.
   Intel's firmware builds are for Intel's chips; nothing says they would
   run here.
5. **Android**: Android 8.1 has no generic bridge from a kernel decoder to
   MediaCodec (that arrived with Codec 2 in later releases).  It needs an
   OMX component of our own in the `media.codec` process, registered ahead
   of `OMX.google.h264.decoder` and falling back to it -- the same
   mechanism every phone vendor used in 2017.  Medium, and well trodden.
   The existing software decoders stay installed and stay the choice for
   everything the hardware one refuses.
6. **Getting the picture to the screen**: a 1080p frame is 3 MB; copying
   it into the buffer the composer reads costs about a tenth of a core at
   30 a second (inferred from memory speed), and scaling it to the
   1024x768 panel on the CPU costs more than 480p does today (measured for
   480p: 11.7 ms a frame).  iOS does this step in the `scaler` blocks:
   another driver.

**Assessment**: possible in principle, months of reverse engineering in
practice, with one tablet to try it on and with step 4 closed by the
owner's own rule.  Not started.  If the rule on firmware changes, steps 1
and 2 are the place to begin, because they are needed whatever else is
decided and can be checked without the firmware.

## 4. GPU-assisted colour conversion, scaling and composition

How a frame reaches the panel today (read from the code, timed on the
iPad): the decoder writes YV12 into a buffer; `hwcomposer.k93` converts
and scales it straight into the framebuffer with NEON.  One copy inside
the decoder's renderer, one pass in the composer, no GL.

| step, 480p shown full screen (854x480 to 1024x576) | cost |
|---|---|
| decode (`OMX.google.h264.decoder`) | 626 ms of CPU per second of film (measured) |
| convert + scale + show (SurfaceFlinger with the composer) | 351 ms per second = **11.7 ms a frame** (measured) |

The GPU (SGX543, through the port's Mesa driver) could do the conversion
and the scaling in a shader.  But a picture the GPU has drawn reaches the
panel here only by being copied out of GPU memory again, and that copy
alone is **13 ms for a full screen** (measured on 2026-12-03, when games
were moved to the GPU).  So today the GPU route costs more than the NEON
pass it would replace.  It becomes worth doing only with one of:

- the GPU rendering directly into the memory the panel is scanned from
  (not possible with the boot loader's framebuffer as it is used now), or
- the display controller's own video layer with the `scaler` blocks
  (what iOS uses; no driver, same kind of work as section 3).

And it is not where the time goes: at 720p the decoder alone needs more
CPU than the tablet has (below).  **Not built; no change to the working
path.**

## 5. Benchmarks: the software decoder, on the iPad

H.264 clips of the same film at 30 frames a second with AAC sound, played
from local storage by AOSP's player; 20 s windows; image 31, cable store.
Method and script: `android/scripts/videobench.sh` (frames counted by the
composer; lateness from SurfaceFlinger's frame history, which compares
when a frame reached the screen with when the player asked for it -- the
player asks by the audio clock).  Raw output:
`ipad-runs/20261204-alpha/video-sw-480-720-1080.txt`.

| clip | frames shown | not shown | both cores busy | decoder CPU per second | picture against the sound | audio underruns | decoder memory |
|---|---|---|---|---|---|---|---|
| 480p (854x480, Main, 1.2 Mbit/s) | **30.1 a second** | 0 of 640 | 66% | 0.63 s | on time (mean 17 ms early, worst 15 ms late, none over 40 ms) | 0 | 15 MB |
| 720p (1280x720, High, 2.5 Mbit/s) | 15.1 a second | 310 of 625 (49%) | 94% | 1.31 s | mean 42 ms late, worst 68 ms; 45 of the last 127 frames over 40 ms | 0 | 26 MB |
| 1080p (1920x1080, High, 5 Mbit/s) | 0.2 a second | 629 of 633 (99%) | 94% | 1.56 s | the few frames shown were 75-138 ms late | 0 | 55 MB |

Sound never broke: the player keeps the audio and drops pictures.  The
1080p clip was made by scaling the 720p one up (there is no 1080p master
here), which is fair to the decoder -- its work depends on the frame size
and the bit rate -- and says nothing about picture quality.

YouTube in NewPipe the same day, from the tablet's own flash: 360p and
480p at 29-30 frames a second, no underrun
(`newpipe-flash-360p-480p.txt`).

**What this means for the Alpha**: 360p stays the default and 480p the
ceiling, as before.  720p and 1080p need the hardware decoder; no
software tuning closes a gap of that size on two Cortex-A9 cores.

## 6. Not done, and why

- No hardware decoding was attempted: no driver exists, and the firmware
  cannot be had within the owner's conditions as they stand (section 7.4).
- No hardware-decoder benchmark exists, therefore: the table above is the
  software decoder only.
- GPU colour conversion was assessed from measurements already taken and
  not prototyped, because the copy-out cost exceeds what it would save.

## 7. The decoder's firmware on the owner's iPad (2026-12-04, afternoon)

The owner's words: "I approve investigating the use of the existing Apple
A5 video decoder firmware from my personally owned iPad 2 for hardware
compatibility with Slate OS.  Prioritise reusing the existing firmware
unmodified alongside a compatible open-source Linux driver.  Do not bypass
encryption, DRM or firmware signature verification, and do not
redistribute proprietary Apple firmware in the public Slate OS
repository.  Investigate whether a device-local firmware loading approach
is feasible, similar to how Linux distributions handle proprietary
hardware firmware.  Preserve the existing software decoder as a fallback
and document any technical or licensing limitations."

What was done: file names, sizes, section tables and readable text of
**unencrypted** files of iOS 9.3.5's System partition, from the read-only
image taken on 2026-12-03, and the container header of the kernel file.
Nothing was decrypted, no key was used or derived, nothing was copied out
of iOS as firmware, nothing was changed on the iPad.  Evidence (not in the
repository): `ipad-runs/20261204-alpha/vxd-ios-files.txt`.

### 7.1 Where the pieces are

| piece | where on the iPad | form |
|---|---|---|
| the user-space half of Apple's driver | `AppleVXD390Framework` and `AppleVXD375Framework`, in the shared library cache (`/System/Library/Caches/com.apple.dyld/dyld_shared_cache_armv7`) | plain.  70 KB and 60 KB of code, 7 KB of constants each: **no firmware in them** |
| what that half does (from its own messages) | -- | parses H.264 and MPEG-4 headers itself, builds command buffers and surfaces in the manner of a VA-API driver ("MSVDX surface", "No space in command buffer", `H264FW_NalPushSliceData`), and hands them to a kernel service named `AppleVXD390` through IOKit.  The same split as Intel's `psb_video` (section 2) |
| firmware as a file | nowhere: `/usr/share/firmware` holds only the touch controller's and the Wi-Fi chip's; `/System/Library/VideoDecoders` is empty | -- |
| the kernel half, and by elimination the firmware | the kernel file, `/System/Library/Caches/com.apple.kernelcaches/kernelcache` (public lists of such files name a `com.apple.driver.AppleVXD375` in them: [The Apple Wiki](https://theapplewiki.com/wiki/Kernelcache)) | an Img3 container whose 10.7 MB payload is **encrypted**; its two key bags are wrapped with keys only the chip has |

Two things here are inference, not observation: that this iPad uses the
"390" framework and not the "375" one (both are installed; the A4's
decoder is the one publicly called VXD375), and that the firmware is
inside the kernel driver (it is not anywhere else that was looked at; the
kernel file was not opened).

### 7.2 Device-local loading: the mechanism is ordinary and already here

Feasible, and not new to this project: `./cascadia k93 firmware` already
copies the Wi-Fi chip's firmware and the touch controller's from the
owner's own iOS (`/usr/share/firmware/...`, plain files, over ssh) into
`build/k93/firmware`, which the bundle puts under `/lib/firmware`; none of
it is in the repository.  A decoder driver would ask for its firmware the
same way (`request_firmware()`, `/lib/firmware/apple/...`) and fall back
to the software decoder when the file is absent.  Outside this project the
same pattern is the rule for firmware that may not be redistributed: the
Asahi Linux installer collects Apple's firmware from the user's own macOS
at install time, including one blob that sits inside the macOS kernel
binary ([Asahi, November 2022](https://asahilinux.org/2022/11/november-2022-report/);
Debian's [asahi-fwextract](https://packages.debian.org/sid/asahi-fwextract)),
and distributions ship the extraction tool and an empty
`/lib/firmware/vendor`.

So the loading approach is not the obstacle.

### 7.3 The obstacle

On macOS for Apple Silicon the kernel binary that Asahi reads is not
encrypted.  On this iPad it is.  The decoder's firmware therefore has no
copy at rest on the device that can be read without decrypting the kernel
file -- which the owner's condition excludes, and which this assistant
does not do in this project in any case (work toward decrypting Apple's
firmware was stopped by its safety system earlier, STORAGE_ARCHITECTURE.md
section 12.1).

| route to the firmware | what it is | status |
|---|---|---|
| the kernel file on the iPad, or the same file in Apple's public IPSW | decryption | **closed** by the owner's condition; not attempted |
| the memory of the running iOS, where the boot loader has put the kernel decrypted | not a decryption, but a way round one, through the jailbreak | **not attempted.**  In my reading this is what "do not bypass encryption" is meant to exclude; if the owner reads it otherwise, it is theirs to say, and it is close enough to the work stopped before that it may not be something this assistant can carry out |
| no Apple firmware: Imagination's own MSVDX firmware as Intel published it with `psb_video` in AOSP ([fw/msvdx](https://android.googlesource.com/platform/hardware/intel/img/psb_video/+/android-vts-8.1_r4/fw/msvdx/): `thread1_bin.c`, `msvdx_bin.c`, built for Intel's "mrfld" chips) | a different build of the same family's firmware | **unknown whether Apple's core would run it** (firmware of this family is built per core revision and per customer).  Its header carries Imagination's copyright and no licence text; the permission notice in that tree is on Intel's own files.  Not something to redistribute without clarity, and not tried |

### 7.4 What this means

- "The existing firmware, unmodified, with a compatible open-source
  driver" cannot be done within "do not bypass encryption": the firmware
  cannot be obtained.  That is a property of iOS 9 on this chip, not of
  the loading approach.
- No compatible open-source driver exists either (section 2).  One would
  have to be written against Apple's firmware's own message format, half
  of whose description is in the plain user-space framework and half in
  the encrypted kernel file.
- **The one step that needs neither firmware nor decryption**: power the
  decoder block under Slate OS and read its identification registers
  (the open drivers for this family read a core ID and revision from
  the block before anything else; the offsets are to be taken from their
  headers, and were not checked for this document).  That says exactly which core the A5 carries, and
  with it whether the published register maps and the Intel-published
  firmware are even candidates.  It needs the block's clock and power
  gate driven (section 3, step 1); a mistake there hangs the tablet until
  Power + Home, nothing more.  **Not done; proposed for after Alpha
  0.1.**

### 7.5 Licensing limits, as far as they can be stated here

Not legal advice.  Apple's iOS licence does not grant redistribution of
any part of iOS: nothing Apple-derived goes into the repository, which is
already this project's rule (RELEASE_PREPARATION.md section 3).  Whether
an owner may load firmware from their own device into another operating
system on that same device is a question of that licence and of local
law on interoperability, and differs by country.  H.264 itself is covered
by patent pools whose terms attach to the product a decoder ships in;
that is separate from the firmware and applies to software decoders too.
The software decoders in the image are AOSP's, under AOSP's licences, and
are unaffected by any of this.

## 8. Identifying the core, and Imagination's public firmware (experimental)

The owner's words (2026-12-04): "Proceed with identifying the hardware
video decoder under Slate OS.  Investigate the compatibility of
Imagination's publicly available firmware and existing open-source
drivers with the identified hardware revision.  Verify firmware licensing
and compatibility before attempting to load anything.  Keep this
experimental work separate from the stable Alpha 0.1 build and preserve
the existing software decoder."

Everything for this lives in `android/experimental/vxd/` and in
`/mnt/development/SlateAndroid/research/` (downloaded public sources, not
in the repository).  Nothing of it is in the kernel, the bundle or the
image.  **No firmware has been loaded.**

### 8.1 How the core is identified

From the tablet's Linux, with the port's register tool, by hand
(`android/experimental/vxd/vxd-identify.sh`): switch on the power gates
`HPERF-NRT` (0x3f10102c) and `VDEC` (0x3f101030) -- the registers are the
device tree's own table's, the switch is the one the port's kernel uses
for every block -- read the block's system registers at 0x38100600, and
switch both off again.  The offsets are Imagination's, as Intel published
them with `psb_video` (`src/hwdefs/msvdx_core_regs_io2.h`, MIT-style
licence, copyright Intel and Imagination): `CORE_ID` at 0x630 (group,
core, configuration), `CORE_REV` at 0x640 (designer, major, minor,
maintenance).

### 8.2 The public firmware, and its licence

In AOSP, `platform/hardware/intel/img/psb_video`, tag
`android-vts-8.1_r4`, `fw/msvdx/thread1_bin.c` (2 MB of C arrays):

| build | date | note in Intel's build program |
|---|---|---|
| `BUILD_DEVA_FW1.00.10.1366` (frame- and slice-switching variants) | 2011-11-09 | "VXD3xx_DEVA_DDK_3_0_5" |
| `BUILD_DEVA_FW1.00.10.1419` | 2012-02-23 | "VXD3xx_DEVA_DDK_3_1_2" |
| `MAIN_1452` | 2012-04-17 | "VXD3xx_DEVA_DDK_3_2_4" |
| `REL_1472.1_10`, `REL_1472.3_8`, `REL_1472.3_10`, `REL_1472.3_20` | 2012-09 to 2014-04 | the last is the one Intel's program writes out, as `msvdx_fw_mfld_DE2.0.bin` (Medfield) and `unsigned_msvdx_fw_mrfl.bin` (Merrifield) |

So it is firmware for Imagination's "VXD3xx" decoders -- the family the
names of Apple's own frameworks put the A4 (375) and A5 (390) in.

**The licence, from the file's own header** (Intel 2010 and Imagination):

- "Redistribution and use in binary form, without modification, are
  permitted" provided the copyright notice and the disclaimer are
  reproduced "in the documentation and/or other materials provided with
  the distribution", and Intel's and its suppliers' names are not used to
  endorse products;
- "**No reverse engineering, decompilation, or disassembly of this
  software is permitted.**";
- a patent licence from Intel limited to the software alone ("The patent
  license shall not apply to any combinations which include this
  software.  No hardware per se is licensed hereunder.").

What follows from it: the firmware may be used and passed on unmodified
with its notice; nothing in the text ties it to Intel's hardware; it may
**not** be taken apart, so its compatibility with Apple's core has to be
judged from outside -- its version strings, the open driver that feeds
it, and the hardware's identification -- and its message format learnt
from the open driver, not from the firmware.  Two cautions: the same
tree's RPM spec file says "License: Intel Proprietary" for the package as
a whole, against this header and the MIT-style headers of the sources;
and no patent licence for H.264 comes with any of it.  This is a reading
of the text, not legal advice.  The firmware is **not** copied into this
repository; a build that wanted it would fetch it from AOSP on the
builder's own computer, as the Apple-derived files are made there.

### 8.3 The open drivers

| | licence | what it covers |
|---|---|---|
| `psb_video` (user space, VA-API) | MIT-style | everything above the kernel: headers parsed, command buffers and firmware messages built; all the register definitions (`src/hwdefs`) |
| Intel's kernel driver for the first MSVDX chips (`psb_msvdx.c`, `psb_msvdxinit.c`; public in a Moblin 2.6.31 kernel patch kept by the Yocto project) | GPL | reset, clocks, uploading firmware into the block's own processor, the message area and the interrupt.  Written for the older `msvdx_fw.bin`, not for the builds above |
| Intel's later kernel driver, which loads `msvdx_fw_mfld_DE2.0.bin` | GPL (it is in Intel's Android kernels) | the one that matches the firmware above.  **Not yet located in a public tree** by this investigation |

None of them knows Apple's SoC: its power gates, its interrupt (50) and
its IOMMU (`dart-nrt`) would be this port's to add.

### 8.4 What has to be true before anything is loaded

1. The core answers at the family's register offsets, and its ID and
   revision are ones the firmware's own driver accepts (the later Intel
   driver chooses the firmware file by core revision; that rule has to be
   read from its source first).
2. The block's processor has room for the firmware (its RAM bank
   register against the build's text and data sizes).
3. The block's memory path on this SoC is understood: the family has its
   own MMU, and Apple put an IOMMU in front of it as well.  A decoder
   that writes pictures to wrong addresses overwrites memory.
4. The owner has seen 1 to 3 and said yes.

Until then: identification only.

### 8.5 Result of the identification (the iPad, 2026-12-04 12:51)

`vxd-identify.sh all`, Android stopped, bundle e1a6220c; raw output in
`ipad-runs/20261204-alpha/vxd-identify.txt`.

| | |
|---|---|
| before power | the ID words read as changing rubbish (a dead block) |
| gates | `HPERF-NRT` and `VDEC` both settled at once; the block's clock source was already enabled by the boot loader |
| **CORE_ID** | `0x03039bc7`: group 3, core 3, configuration `0x9bc7` |
| **CORE_REV** | `0x00030007`: revision **3.0.7** |
| read twice | identical |
| the block's own processor | not running (its registers read zero), as expected with no firmware |
| afterwards | both gates off again, the tablet unaffected; Android started normally afterwards |

So the decoder is where Apple's device tree says, it is an Imagination
core that answers at the family's standard offsets, and its revision is
3.0.7.  **That is all that was established.**

**Not done**: the comparison of this core with what the open drivers and
the public firmware expect (section 8.4, points 1 to 3).  The assistant's
safety system stopped that analysis when it began, and it is not to be
resumed by rewording; a later session should not expect this assistant to
carry it.  Nothing was loaded into the block, and nothing about the
decoder is in the Alpha build.  The software decoders are unchanged.
