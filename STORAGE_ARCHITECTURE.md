# Storage architecture — Slate OS, Android edition

Requirement (2026-12-02): the tablet must stay usable with the computer
switched off.  Essential system, launcher, settings, networking and a set
of applications local; network storage optional expansion; applications
that live on the network marked unavailable when the server is gone,
without freezing anything.

This document says what exists, what stands between that requirement and
this iPad, and what is proposed.  **Nothing here writes to the iPad's NAND,
and nothing will without explicit approval.**

## 1. What the iPad gives Linux today

Checked on the running iPad, 2026-12-02 (Linux edition's kernel):

```
/proc/mtd          empty
/proc/partitions   ram0 (the initramfs), loop0 (a SquashFS held in RAM)
/dev               no mtd*, mmcblk*, sd*, nand*
```

There is **no local persistent storage visible to Linux on the iPad 2**.
The Linux edition lives entirely in RAM: the kernel and its initramfs
arrive over USB (kDFU) and what it calls persistence is a tarball kept on
the computer (`ui/scripts/state.sh`).

Why:

- `dts/k93ap.dts` has no NAND node, on purpose: the iPad 2 the port was
  written on has raw MLC NAND under Apple's VSVFL + YAFTL, "not PPN -- the
  mini's mtd-apple-h2fmi does not apply and must never be pointed at this
  flash".
- The iPad mini 1's NAND support (`apple-ppn`, the clean FTL, LwVM,
  `iosnand`, Linux on its own LwVM volume beside iOS) is for **PPN** flash.
  A second iPad2,1 tested upstream had PPN; "Linux on a PPN iPad 2's NAND
  would take the mini's PPN code with this iPad's geometry: not done"
  (`devices/a5/docs/k93-bringup.md`).
- **This iPad's flash is PPN** (found 2026-12-03, section 9).  What
  follows in this item is how the question stood before:
  which kind this iPad has was not known.  The IPSW's device tree has
  the fields zeroed (iBoot fills them at boot).  It is a read-only question
  to the running jailbroken iOS (`ioreg`, `ppn-device`), see section 6.
- USB host mode works on the mini's Lightning port; on the iPad 2 it is
  untested ("waits for a 30-pin USB adapter").

So the three things a standalone tablet needs each have their own gap:

| need | today | gap |
|---|---|---|
| boot with no computer | kDFU from the computer over USB | the mini's "PC-less" route (`tools/k93-pcless.sh`: kernel + ramdisk as files on iOS's System partition, started by `linux` in an iOS terminal) exists for the iPad 2 but was never installed on this one; it writes ~32 MB of files to System through iOS.  And this iPad's jailbreak (Carbon) is semi-untethered: after every reboot someone must open Carbon on the glass before either route works |
| `/system` readable locally | NFS | a NAND read path for this iPad's flash, or USB storage |
| `/data` writable locally | NFS | a NAND **write** path (the mini's took months and had one incident, `docs/research/p105-nand-incident-20261116.md`), or USB storage |

RAM is not an answer: 468 MB cannot hold a compressed Android system
(several hundred MB) and run it, and `/data` in RAM is lost at every
reboot.

## 2. What is implemented: the store

`/system` and `/data` are **images** -- `system.sfs` (SquashFS, lz4hc,
read-only) and `data.img` (ext4) -- mounted by
`android/target/slate-android`, plus `ramdisk.img` unpacked into a tmpfs.
Images rather than bare directories because Android needs SELinux labels,
xattrs, file capabilities and SQLite's locking exactly as on a real disk,
and NFS gives none of those; a block device holding one file system gives
all of them, and the server only ever sees reads and writes of one file.

**From the computer the two images come as network block devices (NBD),
not as files over NFS through loop devices** -- since 2026-12-03, when the
second way was found to lose writes:

- *What was seen.*  Google Play downloads of 200 MB and more failed their
  SHA check in Aurora Store, three times out of three.  A 220 MB file of
  random bytes pushed to `/data` read back with 105 of its 53 710 pages
  holding other files' old contents.  The kernel log had 28 lines
  `loop: Write error at byte offset ...` in half an hour, each followed by
  ext4's `I/O error 10 writing to inode ...`, and one read error on the
  system image (`SQUASHFS error: Failed to read block`).  No NFS request
  had failed or been retransmitted (`/proc/self/mountstats`).
- *Why.*  The loop driver does its I/O in kernel worker threads.  In a
  worker the NFS client allocates its request structures with
  `__GFP_NORETRY` (`nfs_io_gfp_mask()` in `fs/nfs/internal.h`): when
  memory is short the allocation is not waited for, the write returns
  `-ENOMEM`, the loop driver reports an I/O error, and ext4 drops the
  page.  On 468 MB with a large download in the page cache twice (once
  for ext4, once for the NFS file) memory is short all the time.  Nothing
  is wrong with the cable or the server; any loop device over NFS on a
  small machine has this.
- *The damage.*  Checked with Android stopped: `e2fsck -fn` clean; every
  installed APK either matches its SHA-256 in `apks/MANIFEST.tsv` or
  passes its archive's CRCs.  The lost pages were in downloads that were
  thrown away.  How long it had been happening is not known (the kernel's
  log only went back half an hour), so a copy of `data.img` from before is
  kept (`store-backup/`).
- *The repair.*  `store.sh up` now also runs `nbd-server` (same container,
  the cable's address only, port 12050, the iPad's address only): exports
  `system` (read-only) and `data`.  `slate-android` attaches them as
  `/dev/nbd0` and `/dev/nbd1` with BusyBox's `nbd-client` and mounts those.
  The kernel's NBD client was already in the kernel; it was written to be
  a block device under memory pressure.  If the server has no NBD the
  launcher falls back to the loop devices and says so in the log.
- *Verified on the iPad.*  Three 220 MB files written with two
  applications running, all three read back with the right SHA-256; no
  storage error in the kernel log (`ipad-runs/20261203-storage/`).  Start
  of Android to the launcher: 39 s (42-48 s before).  The cache is no
  longer held twice.
- *What NBD does not have:* NFS's `hard` behaviour.  If the TCP connection
  dies (not a short stall: TCP rides those out) the device returns errors
  until Android is stopped and started.  Do not pull the cable while it
  runs -- which was already the rule.

NFS remains for the plain files: the ramdisk, the GPU pack.

Where the files are is one setting (`/etc/slate-android/store.conf`):

| `STORE_KIND` | meaning | state |
|---|---|---|
| `nfs` | a directory on the computer (`android/scripts/store.sh`: unfs3 and nbd-server in docker, ports 12049 and 12050, the iPad's address only); the images from `STORE_NBD` ("10.55.0.1 12050"), or through loop devices if that is empty | **verified** over the USB cable from the iPad: 7.3 MB/s read, 5.4 MB/s write (2026-12-02).  Over Wi-Fi: not yet tested |
| `none` + `SYSTEM_SRC`/`DATA_SRC`/`RAMDISK_SRC` naming block devices | the tablet's own storage | used by the emulator (three virtio disks); on the iPad it waits for a block device to exist |

The same launcher therefore serves the local case the day there is a local
block device: nothing in Android's side changes.

**How fast the cable is, and what that costs** (iPad, 2026-12-03,
`ipad-runs/20261203-perf/cold-start-io.txt`).  Plain TCP from the computer
to the tablet over the USB link: 7.2 MB/s.  A sequential read of a block
device: 7.1 MB/s, so the block protocol adds nothing; one 4 kB read: 2 ms.
The tablet is mostly idle while it reads (14% of the two cores in the
kernel): the limit is the port's USB gadget link, not the CPU.  That
speed is what an application's first start costs.  NewPipe, its process
killed and its files still in memory: 2.4 s.  The same with the page
cache emptied, as after another large application: 11.1 s, 65 MB read
(54 MB of it the system image's own libraries and framework), most of the
time waiting.  VLC: 1.3 s and 7.4 s (42 MB).  Settings: 0.9 s and 2.2 s.
A local block device several times faster than the cable would make the
second figure of each pair approach the first; nothing else here will.

The link that carries the store must be one Android does not manage
(`usb0` on the iPad): Android's netd destroys every socket on an address
its services remove, and the block devices' connections with them (seen
in the emulator: ANDROID_DEVELOPMENT.md, the second boot).

The NFS mount is `hard`: if the server goes away, everything touching
it blocks until it returns (the block devices: see above).  That is correct for a
development store and wrong for the requirement; it is why the system must
not live there in the end.

## 3. Target design

```
 local (always there)                      optional (a computer)
 +-----------------------------+           +---------------------------------+
 | system.sfs   read-only      |           | cloud volume: ext4 image on NFS |
 | data.img     apps + data    |           |   -> loop -> vold "private      |
 | boot files                  |           |      volume" (adoptable storage)|
 +-----------------------------+           | APK library (the Slate Store's  |
                                           |   repository, HTTP)             |
                                           | backups of data.img             |
                                           +---------------------------------+
```

- **Local** applications: installed to `/data` as on any Android device.
- **Cloud** applications: installed on (or moved to) a second volume that
  Android already knows how to lose.  vold's adoptable storage is exactly
  "applications on a volume that may not be there": when the volume is
  unmounted, PackageManager marks its applications unavailable (greyed
  icons), kills their processes, and the rest of the system carries on;
  when it returns they come back.  The volume would be an ext4 image on
  NFS, attached as a loop device and presented to vold as a disk (8.1
  already has a loop-backed "virtual disk" for testing adoptable storage:
  `sm set-virtual-disk true`).
  **Works in the emulator, NFS and all** (2026-12-03, sections 7 and 8):
  `android/target/slate-cloud`.  Not run on the iPad.
- **Never freezing**: the cloud mount must be `soft` with short timeouts,
  so a dead server turns into I/O errors, not hung processes; and a small
  watcher in the outer Linux pings the server and tells vold to unmount
  the volume as soon as it stops answering (and to mount it when it
  returns).  **Built and tested in the emulator** (`slate-cloud watch`,
  section 8).
- **Choosing local or cloud**: an application is installed locally and
  moved (`pm move-package`, or Settings > Apps > the application >
  Storage > Change) -- tested with `pm`, not by touch.  Installing
  straight to the volume is not tested.
- **Remote** (run on a computer, streamed): Waydroid or an Android
  container on the PC with scrcpy-style streaming to a client app.  Not
  started; lowest priority by instruction.

## 4. Routes to local storage on this iPad

Each is a proposal.  None has been started; the ones that write to the
NAND need explicit approval per step.

### A. USB storage through the 30-pin connector (no NAND involvement)

A Camera Connection Kit (USB or SD) on the dock connector, the iPad as USB
host, `/system` and `/data` on the stick or card.

- For: touches nothing of iOS; fully reversible (pull it out); the
  launcher already takes block devices.
- Against: host mode is untested on this board; the dock connector is then
  busy, so **no charging and no cable to the computer while Android runs**
  (battery only, ssh only over Wi-Fi); power to the stick comes from the
  iPad.  Needs the adapter in hand.
- Still needs a computer (or the PC-less route) to boot.

### B. The iPad's NAND, read-only, for `/system` (PPN flash only)

If the flash is PPN: port the mini's read path (`iosnand`: FTL -> LwVM ->
NBD, "never writes to the NAND") to this iPad's geometry, and keep
`system.sfs` as a file on iOS's System partition, put there by iOS itself.
System is not file-encrypted, so Linux can read it (the mini does).

- For: Linux never writes; iOS's own filesystem does the one write.
- Against: System's free space is small (hundreds of MB; to be measured);
  `/data` is still not local; the port is untested on this board.
- Writing a file to System through iOS modifies the NAND in the ordinary
  sense: **needs approval**.

### C. A Linux volume on the NAND beside iOS (PPN flash only)

The mini's layout: iOS's Data shrunk by iOS, a third LwVM volume for
Linux/Android, ext4, written by the clean driver.

- For: the real thing -- a dual-boot tablet with its own storage.
- Against: it is the most invasive operation this project knows (partition
  table rewrite, a writer on Apple's FTL).  The mini needed a specification,
  an offline validator and a recovery tool, and still had one incident.
  Not ported to the iPad 2.  **Needs approval at every device step**, a full
  iOS backup first, and realistically several sessions.

### D. Raw NAND (if this iPad has it)

VSVFL + YAFTL would have to be implemented for Linux from scratch
(openiboot's GPL implementation of the older VFL/YAFTL is the starting
reference).  Reading alone is a research project; writing is further out
than C.  If the flash is raw, A is the only near-term route.

### Recommendation

1. Find out the flash kind and iOS's free space (read-only, section 6).
2. If an adapter can be had: A first -- it proves the whole local design
   with no risk to iOS.
3. In parallel decide whether C is wanted at all; it is the only route to
   a tablet that needs neither a computer nor an adapter, and it is the
   risky one.

## 5. Independent operation today

Honest status: **not independent.**  With the computer off, the iPad cannot
boot Android (the kernel comes over USB) and could not run it (the system
is on NFS).  With the computer on, over the cable, the design works as far
as it has been tested (see ANDROID_DEVELOPMENT.md).

## 6. Read-only questions for the next time iOS is jailbroken and on the cable

`android/scripts/ios-probe.sh` asks them over ssh and writes the answers to
`/mnt/development/SlateAndroid/ios-probe.txt`.  It only reads.

- `ioreg` for `flash-controller0/disk`: `ppn-device`, `device-readid`,
  `#ce`, `#ce-blocks`, `#block-pages`, `#page-bytes` -- PPN or raw, and
  the geometry.
- `df -h`: free space on System and Data.
- `ls -la /dev/rdisk0*`, the LwVM volume count.

## 7. Applications on a volume that goes away: emulator test, 2026-12-03

The mechanism the cloud volume rests on, with vold's own 512 MB virtual
disk (a loop device over a file in `/data`) standing in for the image on
NFS.  Emulator; nothing here involved the iPad or a network.

```
sm set-virtual-disk true                 -> disk:7,0 (adoptable)
sm partition disk:7,0 private            -> private:7,2 mounted <uuid>
                                            /dev/block/dm-0 on /mnt/expand/<uuid>
adb install puzzles.apk                  -> /data/app/...            (local)
pm move-package name.boyle.chris.sgtpuzzles <uuid>
                                         -> /mnt/expand/<uuid>/app/...  Success
am start ...                             -> runs from the volume
sm unmount private:7,2                   -> its process is killed; the package
                                            leaves `pm list packages` (stays in
                                            `-u`); starting it: "does not exist";
                                            launcher in front, system up
sm mount private:7,2                     -> the package is back and starts
```

So Android already does what the requirement asks of a cloud application:
unavailable, not broken, and nothing else disturbed.  What it needed:

- `CONFIG_MD`, `CONFIG_BLK_DEV_DM`, `CONFIG_DM_CRYPT`, `CONFIG_CRYPTO_ESSIV`
  (a private volume is always a dm-crypt device; its key stays in `/data`
  on the tablet, so the image on the server is ciphertext);
- `loop.max_part=7` on the kernel's command line (vold partitions the
  disk with sgdisk and waits for the partitions' uevents; a loop device
  has none without it -- the first attempt waited 180 s and gave up).

Both are in the Android edition's kernel configuration and device tree
now.  Choosing where an application goes is `pm move-package` (Settings >
Apps > an application > Storage > Change does the same); installing
straight to the volume (`pm install --install-location`, a default volume)
is not tested yet.

Not answered by this test, and the part that decides whether the design
holds: what happens when the volume disappears **without** `sm unmount` --
a dead NFS server under a mounted ext4.  The plan (soft mount, a watcher
that unmounts on the first missed ping) exists to turn that case into
this one; it has to be built and the server pulled to know.

## 8. The cloud volume over NFS, and the server pulled: emulator, 2026-12-03

`android/target/slate-cloud` (in the boot bundle and the emulator's
initramfs, `/usr/local/bin/slate-cloud` in the outer Linux):

| | |
|---|---|
| `slate-cloud attach` | mounts the server's export **soft** (`timeo=30,retrans=2`) inside Android at `/data/misc/vold/cloud`, points vold's virtual disk at `cloud.img` on it, turns the virtual disk on.  An image Android has adopted before is recognised and mounted |
| `slate-cloud adopt` | first time only: `sm partition ... private` (erases the image) |
| `slate-cloud watch` | every 3 s a TCP connection to the server's port; two failures in a row: `sm unmount`; two successes after that: `sm mount` |
| `slate-cloud detach`, `status` | |

Configuration `/etc/slate-android/cloud.conf` (`CLOUD_HOST`, `CLOUD_PORT`,
`CLOUD_EXPORT`, `CLOUD_IMAGE`); the defaults are the store's own server
and a `cloud.img` beside `system.sfs`.  On the server, once:
`truncate -s 8G /mnt/development/SlateAndroid/store/cloud.img`.

The test: a second NFS server (the store's container, bound to 127.0.0.1
only, its own directory) with a 1 GB image; the emulator's Android
reaching it through QEMU's user network.

1. `attach`, adopt: 17 s to partition and format through NFS.  An
   application moved to the volume in 12 s and ran from it.  On the server
   the image is ciphertext, 49 MB of the sparse 1 GB actually used.
2. **Server stopped with the application in the foreground, no warning.**
   The kernel: `nfs: server not responding, timed out` and an I/O error on
   the loop device about every 9 s -- errors, not a hang.  Android:
   launcher, Settings and the package manager went on answering; no crash,
   no "not responding" dialog.  The application on the volume was stuck in
   disk wait and showed nothing.  The volume still read "mounted".
3. `sm unmount` by hand against the dead server: done in 22 s; the
   application's process gone, the package no longer listed, the system
   as before.
4. Server started, `sm mount`: 4 s, `e2fsck` found the filesystem clean,
   the application started.
5. The emulator restarted with the volume attached (the unclean case: no
   `detach`): the launcher clears vold's virtual disk before Android
   starts, the application is simply absent; `slate-cloud attach` brings
   volume and application back.
6. The same outage with `slate-cloud watch` running and nobody touching
   anything: noticed in 6 s, the unmount asked for at once and finished
   within about a minute (the application was mid-read), launcher in
   front, application hidden, 0 crashes, 0 ANRs.  Server back: mounted
   again within seconds of the second good answer, the application
   started in 7.6 s.

What this does not show:

- **the iPad**, and NFS over its Wi-Fi rather than a loopback: timings
  will differ, and a flaky link (as opposed to a dead server) may make
  the watcher flap.  `CLOUD_STRIKES` is the knob;
- the cloud share beside the system's own `hard` mount of the same export
  (the iPad today; `nosharecache` is there for it, untested);
- an application writing heavily at the moment of loss: whatever it had
  not synced is lost, as on any pulled disk.  The filesystem came back
  clean here; that is one observation, not a guarantee;
- "greyed icons" in the launcher: the package simply disappears from the
  launcher's list while the volume is away, and returns;
- vold's virtual disk is a development feature (a property and one fixed
  path).  It is the least code that works; a second disk, or a tablet
  that is not a userdebug build, needs a proper `voldmanaged` entry.

And one thing it makes plain: **as long as `/system` and `/data`
themselves are on the server, none of this makes the tablet independent.**
The cloud volume is the optional half of the design; the local half still
waits for local storage (section 4).


## 9a. The store on the flash, and `/data` without a writer (2026-12-03)

Runs on the iPad since the evening of 2026-12-03, with and without the
cable.  Two things it needed that the design did not foresee: an SELinux
`fs_use_xattr` rule for `overlay` (without it Android deletes every
application's data at start: the development log has the trace), and the
flash reader's waits made independent of scheduling.

```
iOS writes (once, over ssh):      /slate/system.sfs  ramdisk.img  gpu/sgx2d  [data-seed.sfs]
                                  on its System partition (HFS+, the flash, iOS's own FTL)
Linux reads (every start):        k93nand serve -n 4 System  ->  /dev/nbd4  (read-only)
                                  mount -t hfsplus -o ro /dev/nbd4 /mnt/ios
                                  /mnt/ios/slate  ->  the store
Android's /system:                loop device over system.sfs (SquashFS, zstd)
Android's /data:                  overlay: lower = data-seed.sfs (read-only)
                                           upper = tmpfs (256 MB at most; cold pages go to zRAM)
                                  or the tmpfs alone, when there is no seed
```

- `STORE_KIND=auto` chooses per start: a computer on the cable whose store
  answers -> the cable (NFS and block devices, `/data` persistent, as
  before); otherwise the flash.  One bundle serves both.
- **Nothing Android writes survives a power-off in the flash mode.**
  Installed applications, settings, Wi-Fi keys entered there: gone at the
  next start; what the seed held is back.  That is what "no flash writer"
  costs.  Persistent `/data` on the tablet needs a writer for this iPad's
  flash layer (section 9 and below), which is neither written nor approved.
- Room on System: 104 MiB free as iOS left it.  The dictionaries of the 53
  languages the owner does not use take about 240 MiB of disk (they are
  HFS-compressed: 392 MiB of content).  Boot files 37 MiB, store 202 MiB;
  what is left decides the size of the seed.
- A restore of the dictionaries writes them uncompressed: any language can
  be put back, all at once would be about 48 MiB short.

### The flash layer on this iPad is not the iPad mini's

The port's specification (`devices/a5/docs/research/p105-nand-spec.md`)
describes the mini on iOS 8.4.1: user pages of type 1, LBA at bytes 8-11,
four LBAs to a 16 KiB page.  Here (iOS 9.3.5, PPN 1.0): user pages of type
0, LBA at bytes 12-15, one LBA to an 8 KiB page.  The table of contents
(0x1c) and context (0x1f) types are shared.  So the port's writer cannot be
used as it is, and its own note (`p105-nand-other-ios.md`) says why a
difference matters: the context is global, and a wrong one breaks the map
of the whole disk, iOS included.  A writer here starts with a complete dump
(the first attempt stopped at 613,984 of 1,921,137 pages when the tablet
reset) and an offline model that rebuilds iOS's own tables byte for byte
before anything is written.  In the partial dump: 408 pages of type 0x1e in
two block groups, 916 of type 0x1f in three, 8 of type 0x43 in one; block 0
and blocks 2042-2047 hold pages that are not in this format at all (boot
and device-information areas).

## 9. The flash itself, read from Linux: iPad, 2026-12-03

With the owner's permission to investigate the NAND (reads only; nothing
was programmed or erased, and the tools used cannot).  Evidence:
`/mnt/development/SlateAndroid/ipad-runs/20261203-nand/`; tools:
`android/nand/`.

**What the chips say** (`nandctl readid`, `ppninfo`, `params`):

| | this iPad 2 | the iPad mini the port's NAND code was written on |
|---|---|---|
| kind | **PPN**, READ ID `50 50 4E 01 00 06` (PPN 1.0.6), both buses | PPN 1.5.5 |
| firmware | `020076P` | `040472P_HYNIX_B_` |
| packages | one per bus, CE0 | the same |
| CAUs per package | 2 | 2 |
| blocks per CAU | 2048 | 1064 |
| pages per block | 256 | 256 |
| page | 8192 + 32 bytes | 16384 + 64 |
| bus mode left by the boot chain | single data rate (`FMC_ON` = 1) | DDR (5) |
| raw size | 4 dies x 2048 x 256 x 8 KiB = 16 GiB | 17.9 GB |

**How iOS 9.3.5 keeps its data on it** (from the metadata of all
1,921,834 written pages, `k93scan meta`, 13 minutes, no bus error):

- One 16-byte record per page, after the first 1024 bytes of data: type,
  a 48-bit write sequence, a second 32-bit stamp, the logical block.  A
  logical block is **one 8 KiB page** (the mini: four 4 KiB blocks and four
  records to a 16 KiB page, and the two 32-bit fields the other way round;
  user data is type 0 here, 1 there).
- Writes go round the four dies in turn; the last page of every fourth
  die's block is a table of contents (type 0x1c); a handful of blocks hold
  the translation layer's own state (types 0x1e, 0x1f, 0x20, 0x21, 0x30,
  0x40, 0x43); 38 blocks answer "retired".
- Logical blocks 0 to 1,950,583: 14.9 GiB.  1,097,042 of them have a
  page: 8.4 GiB (which includes blocks iOS has freed and not yet erased).

**The map holds.**  Taking, for each logical block, the page with the
highest write sequence -- no parsing of the translation layer's own
tables -- and reading single pages through it:

1. logical block 0 begins with LwVM's signature (`6a9088cf...`);
2. its partition table is consistent only when the 16 metadata bytes are
   taken out at offset 1024: System 2041 MiB in 128 chunks of 16 MiB,
   Data 13,175 MiB in 824 chunks, flagged encrypted; 15.0 GiB in all, no
   room left over;
3. the first block of System, found through that table, is an HFSX
   volume header: 8 KiB blocks, 2041.1 MiB, 65,358 files, **124.9 MiB
   free**, last written by iOS the morning of the scan.

So **Linux can read iOS's System partition on this iPad**, page by page,
without a kernel driver.

**The whole of System, read and checked.**  All 261,256 logical blocks of
the partition through the map (`k93scan pages`, 374 s): every page that
exists carried the logical block asked for; 15,115 blocks have no page
(HFS+ says 15,981 are free).  The 2 GB image on the computer
(`ios-system.hfsx`, not in git):

- lists 65,358 files, the number in the volume header;
- `SystemVersion.plist` says 9.3.5, 13G36;
- the shared library cache, 509 MiB, carries Apple's signed SHA-1 of each
  of its 130,272 pages: **all 130,272 match**.  That is a quarter of the
  partition verified against hashes made in 2016, through a map worked out
  this afternoon.

**A mount in six seconds.**  The last page of every full block group is a
table of contents: the logical block of each of its 1023 pages, in the
order they were written.  1862 tables, the first page of every block, and
the 965 pages of the seven groups still being filled give the same map as
the 13-minute scan of every page: 1,097,042 logical blocks, **none
different** (`k93fastmap.py` offline, then `k93nand map` on the tablet:
12,898 page reads, 6.3 s).  No two groups overlapped in time, so no
ordering had to be settled page by page; the code for that case exists
and has not been exercised.

**A block device, mounted.**  `k93nand serve System` on the tablet's Linux
while Android ran: `/dev/nbd4`, 2041 MB, read-only; `mount -t hfsplus -o
ro`; `ls`, `df` (125 MB free) and the version file as expected; the shared
cache and the kernelcache hashed on the tablet equal the copies on the
computer (SHA-256).  A read-only loop device over the 511 MiB cache file
on that mount -- the form a system image there would take -- hashes the
same as well (61 s; `loop-over-hfs-file.txt`).

| | iOS's System from the flash (`k93nand`) | Android's store on the cable (section 2) |
|---|---|---|
| sequential read | 9.2 MB/s | 7.1 MB/s |
| 546 MiB read and hashed | 62 s | -- |
| a scattered 4 KiB read | about 1.4 ms | about 2 ms |
| time before the first block | 6.3 s (the map) | under 1 s |

So a system image on the flash would start applications a little faster
than the cable does, from a reader that is a user-space program driving
the controller by hand.

Limits of this reader, plainly: Linux's HFS+ does not replay iOS's
journal (the volume says "not cleanly unmounted": iOS was stopped by
kloader, not shut down), so a file iOS wrote in its last seconds may be
missing or stale; logical blocks iOS has freed still read as their old
contents; Data is served as it is on the flash, encrypted.

**An incident, and what it taught.**  A reader was killed in the middle
of its work (a `timeout` had killed the ssh session; the tool was then
killed by hand).  From then on both packages answered every command with
a general error (0x51 / 0x55).  The port's notes describe the state and
the way out, and it was followed with the port's own allowed commands: a
reset (FFh) of both packages, the slow bus timing, the power state set to
"asynchronous" as the boot chain does at every start (the one setting the
port's reader may change: the package's interface, nothing stored), the
working timing back.  One thing was new: a reset of one package returns
the *other* to low power, so both are reset before either's power state
is set (`k93recover`).  Afterwards 4096 pages were read again: identical
to this morning's.  Nothing was programmed or erased at any point; the
tools now stop only between pages.  `android/nand/README.md` has the
rules.

**What is on System**, since its free space decides what can be put
there (from the image's file list):

| | MiB |
|---|---|
| free | 125 |
| `System/Library/Caches` (the shared library cache, the kernelcache) | 522 |
| `System/Library/PrivateFrameworks` | 291 |
| `System/Library/LinguisticData` (keyboard dictionaries, all languages) | 266 |
| hard-linked files (`HFS+ Private Data`) | 254 |
| `System/Library/Fonts` | 98 |
| `usr/standalone/update` | 47 |
| `Applications` | 68 |
| `Library/Wallpaper` | 30 |

**What this changes in section 4.**  Routes B and C are open (they needed
PPN).  Route D is void.  And two things are now known that narrow them:

- System has 125 MiB free.  The boot files for a start without a computer
  (33 MB) fit; Android's system image (247 MiB) does not, as System is
  today.
- **iOS can do the writing.**  System is plain HFS+, not encrypted.  A
  file iOS puts there (over ssh, with iOS's own flash layer) is a file
  Linux can read at 9 MB/s with the reader above.  So Android's *system*
  -- which is read-only anyway -- can live on the tablet's flash without
  Linux ever writing to it: no new flash writer, none of the risk that
  comes with one.  What it needs is 289 MiB on System (system image 247,
  boot bundle 31, GPU data 10, ramdisk 1) against 125 free: 165 MiB of
  iOS's own files would have to go (the keyboard dictionaries alone are
  266), which changes iOS and is the owner's decision.
- Android's *data* is the part that needs a writer.  Until one exists and
  is trusted, data stays where a mistake costs nothing: on the network
  (as today), or on USB storage.
- The record layout differs from the one the port's *writer* was built
  and proved on (the mini, iOS 8.4.1).  Its reader's rule works here; its
  writer cannot be assumed to.  A writer for this layout is new work and
  the dangerous kind: the translation layer's state is shared by the
  whole disk, iOS included.

`STANDALONE_INSTALL_PROPOSAL.md` has the plan that follows from this.

## 10. Persistent `/data` on the existing Data partition: the investigation (2026-12-04)

The owner's order: investigate persistent Android storage on the existing
user Data partition, file-backed first, no raw NAND writes, no
repartitioning, nothing destructive without approval.  **Everything in
this section was done on the computer, on the image of the flash made the
night before (section 9, `ipad-runs/20261203-nandfull/`; the tool is
`android/nand/k93ftl.py`, its output `ftl-analysis.txt` there).  Nothing was
sent to the tablet, and nothing on it was changed.**

> **Direction changed by the owner later the same morning.**  "Leave
> hardware-key extraction, decryption of existing iOS user data and
> protected Apple firmware alone.  Investigate legitimate storage
> alternatives using iOS filesystem interfaces, dedicated container files
> and simulated flash storage.  Develop and test the storage architecture
> against synthetic data before proposing any physical storage
> modifications."  So of the options below: **R is closed** (it needs
> Data's keys), 10.4 is not pursued, and 10.5's step 2 (running iOS's own
> code) is not pursued either.  **F1 is not being developed further**: it
> remains a description of what a writer would have to be, with its
> central assumption unverified.  Section 11 is the work that followed.
> Section 12 is where the driver question stands after the owner's later
> approval to develop one in simulation.

### 10.1 The fact that shapes every option

"A file on Data" is a file only while iOS runs: iOS's file system and
iOS's flash layer make it one.  While Slate OS runs, iOS does not, and
underneath there is only the flash.  So:

- **Reading** a file iOS made is what section 9a already does (for
  System): no write of ours anywhere.
- **Writing** to a file, from Linux, is programming flash pages through a
  translation layer of our own, whatever the file is called.  A container
  file on Data does not avoid the writer; it avoids *everything else*
  that is dangerous (the partition table, shrinking Data, iOS's file
  system structures).

There is no third party that could do the writing for us while Android
runs.  A route with no flash write by Linux keeps the data somewhere else:
the network or USB.

### 10.2 What the image shows (verified offline)

| question | answer | how |
|---|---|---|
| is Data readable as it lies on the flash? | **No, none of it.**  Block 0 has no HFS+ signature; 401 of 401 sampled blocks do not compress at all (System: 252 of 401 do) | `k93ftl.py cipher` |
| so can Linux find a file on Data by itself? | Not without iOS's keys: even the catalog is ciphertext.  The file's place would have to be read out *in iOS* (its raw device gives the file system's structures in clear -- **expected, not checked on this iPad**), or Linux would need the keys (10.4) | -- |
| how much erased flash is there? | **258 block groups erased on all four dies: 2.0 GiB.**  1753 groups full, 19 partly written, 18 with a retired block | `k93ftl.py groups` |
| how much of what is written is stale? | 1.79 million user pages written, 1.07 million logical blocks alive: iOS reclaims lazily | the map |
| which translation layer is it? | Not the iPad mini's.  Context pages begin `CX01` (version 3); the map is kept on the flash as index pages (type 0x1e, 2048 entries each) in their own block groups, with their own table of contents (0x1d).  The per-page record, though, follows the mini's rules: one write counter for everything, and a second stamp that is the counter's upper bits (`>> 16`) at the first write and is kept when a page is moved | `k93ftl.py groups`, `context`, `rules` |
| do the user groups follow rules a model reproduces? | In all 1752 full ones: the counter rises strictly through the group in the order of writing; the flags byte is 0; the table of contents is exactly the logical blocks of the 1023 pages, then `ffffffff`.  The table's own record: third field `ffffffff` in all; counter = (first page's - 1) in 1744; second field = the group's span of the counter in 1563.  **Not reproduced yet:** those 8 and 189 exceptions, and the last 16 bytes of each page.  The second stamp is the counter `>> 16` on 1,299,632 of 1,794,107 user pages (the rest were moved and kept theirs) | `k93ftl.py rules` |
| those last 16 bytes of a page? | Not a function of the data alone: pages with identical data have different ones.  7039 distinct values among 7177 sampled pages; a few recur, some with single bits different.  **Unexplained.**  Check bytes of the flash's own controller, or an area outside the error correction, are guesses; what a writer must send there is unknown | `k93ftl.py tail` |
| what state does iOS leave the flash in when the loader takes over? | **Clean.**  The newest context copy (counter 0x172f7243) is newer than every other page in the formatted area (the newest is 0x172f7242): iOS wrote its tables out before it slept under the loader.  Context copies are frequent (79 in the three context groups, 100 to 82,000 writes apart) | `k93ftl.py context` |
| the way back if iOS were ever damaged? | A restore of iOS 9.3.5 (13G36): Apple still signs it for iPad2,1 as of 2026-12-04 (ipsw.me).  It **erases iOS's data**; Carbon and the files in `/slate` would be put back afterwards.  The image of 2026-12-03 is a record, it cannot be written back | one lookup; **the restore itself is not tested and must not be assumed to stay available** |

### 10.3 The options

| | what it is | flash writes by Linux | what the owner gets | state |
|---|---|---|---|---|
| **R** | **read Data from Linux**: iOS puts large files on Data (12 GiB free), Linux decrypts and reads them | none | a seed of gigabytes instead of megabytes: every application installed on the cable is there without it; the system image can leave System and the dictionaries can come back.  Changes made off the cable are still lost at power-off | needs Data's keys (10.4): **not started, feasibility open** |
| **N** | `/data` on the home computer over Wi-Fi | none | persistent at home, as on the cable today; away from home the seed | the outer Linux would have to hold the Wi-Fi link itself and hand Android a wired-looking interface; a Wi-Fi drop stalls `/data`.  Not built.  The server stays on the home network only |
| **A** | USB storage on the 30-pin connector (section 4A) | none | persistent anywhere, with an adapter hanging off the tablet | needs a Camera Connection Kit and USB host mode, untested on this board |
| **F1** | **a container file on Data, written by an append-only writer**: Linux programs whole, already-erased block groups with pages for the file's blocks and closes each with its table of contents.  It never erases, never moves iOS's pages, never writes a context or an index page.  At the next start iOS finds groups newer than its context, takes them in as it does after any unclean stop, and from then on reclaims and checkpoints them itself | **yes: page programs, in erased groups only** | persistent `/data` on the tablet itself, about 2 GiB of writes per session before Linux must stop writing (the erased groups, less a reserve for iOS) | **a proposal.  Not approved, not built.**  Rests on iOS's recovery taking in groups it did not write: inferred from the format and from the mini's sister layer, **not shown for this iPad** |
| F2 | the same file, a complete writer (contexts, index pages, reclaim) as on the mini | yes, including erases and iOS's global tables | no per-session limit | more to get wrong, and what goes wrong is the map of the whole disk.  Not proposed |
| C | a third volume (section 4C) | yes, plus the partition table and a shrink of Data | the same as F2 | strictly more destructive than F1/F2 for no gain here.  Not proposed |

F1 is the "safe file-backed" form of a flash writer: the logical scope is
one file iOS allocated, the physical scope is groups iOS holds as erased
spares, and the structures we would author are the two simplest ones,
matched against 1752 examples but for the exceptions in 10.2.  It is still a raw NAND
write, and stays behind the owner's approval.

### 10.4 What R needs

Data is encrypted twice over: the file system's own structures with one
key for the partition, each file's contents with a key of its own, wrapped
by a class key.  Both chains end in keys the tablet derives from its
hardware key, which never leaves the AES engine.  Linux runs on that same
engine.  Open, in this order, all read-only:

1. does the AES engine still accept the hardware key when Linux runs
   (iOS's boot chain locks some keys before the kernel; which, on this
   board, behind this loader)?
2. the small wrapped keys in the flash's key area (outside the file
   system; reading it is a read of other pages than section 9's);
3. then: Data mounted read-only under Linux, checked against a file with a
   known hash that iOS put there.

If 1 fails, R is closed and F1's file would have to be located from iOS.

### 10.5 What stands before a first write for F1 (all read-only)

1. The model completed: the exceptions in the table's record and the
   page's last 16 bytes explained, a group built by the model identical
   to iOS's, for all 1752.
2. iOS's own mount and recovery code, from the 9.3.5 kernelcache, run on
   the computer against the image plus groups appended by the model (as
   the port ran iOS's partition-table check for the mini).  The only
   evidence short of the device that iOS takes such groups in.
3. The program command for this flash (PPN 1.0.6; the mini's was 1.5.5),
   from this iPad's own boot loader.
4. A ladder for the device, each rung its own approval: one group holding
   blocks of a test file; iOS started; the file, System's signed pages and
   a new full image compared.

None of 1 to 3 touches the tablet.

### 10.6 Recommendation (superseded: see the note at the top and section 11)

As first written: do R's question 1 and F1's steps 1 and 2 next, and ask
for approval of a first flash write only with step 2 passed.  Neither is
being done.  What stands: the cable is the place where data persists
today, and the seed is the copy of it that travels.

## 11. Persistent storage without touching Apple's side: what is possible, and the layers that are ours (2026-12-04)

The owner's terms for this section: no hardware keys, no decryption of
iOS's user data, no protected Apple firmware; iOS's own file-system
interfaces, dedicated container files and simulated flash only; synthetic
data; no raw flash write and no repartitioning without explicit approval.
The goal stays standalone internal storage, with Wi-Fi and USB storage as
optional extras.

### 11.1 What iOS's file-system interfaces can and cannot carry

| route | supported? | why |
|---|---|---|
| iOS writes a file, Slate OS reads it (System partition) | **yes, in use** | System is plain HFS+; this is how the system image, the ramdisk, the GPU data and the seed get onto the tablet (section 9a).  Limit: System is full -- about 10 MiB free with six dictionaries kept |
| iOS writes a file on Data, Slate OS reads it | **no** | everything on Data is encrypted by iOS (10.2); reading it needs iOS's keys, which are out of bounds |
| Slate OS writes into a container file through iOS | **no: there is no such interface** | iOS's file system exists only while iOS runs.  While Slate OS runs, iOS does not: the loader replaces it.  There is nobody to hand a write to |
| Slate OS hands its changes to iOS for the *next* start to store | **no: there is no channel** | it would need somewhere both can reach without the flash: the tablet's memory does not survive the restart into iOS in any defined way, and nothing else on the board holds more than a few bytes |
| the same, through the computer or the home network | works, but is not standalone | this is the seed (section 9a) refreshed from a docked session: what was set up on the cable travels with the tablet.  Limited by System's free room, and it needs the computer |
| Slate OS writes into a container file itself | needs a flash write of ours | the only route to standalone persistence while iOS keeps the flash; section 10's F1 describes it.  **Not approved, not developed further** |

So, plainly: **with iOS left as it is and no flash write by Slate OS,
standalone internal storage cannot be had on this tablet.**  That is a
property of the arrangement (one system at a time, the idle one's file
system unreachable), not of how much work is put in.  What can be done
inside the owner's terms is to make everything *above* the missing piece
ready and proven, so that the day a place for the bytes exists -- the
cable today, USB or the home network as extras, a flash container if the
owner ever approves one -- Android's data on it is safe.

### 11.2 The design above the missing piece

```
Android's /data
   ext4: journal, data=ordered, write barriers on, noatime
   at every start: e2fsck -p first (journal replay, safe repairs)
   if that fails: not mounted, not touched; Android starts in memory on the seed,
                  says so in `slate-android status`, nothing of the session kept
a block device that honours "flush"       <- the one requirement on whatever is below
   today: the computer's store on the cable (NBD)
   optional: USB storage; the home network
   not available: a container on the tablet's flash
```

### 11.3 Tested: power cuts on a simulated disk (emulator, synthetic data)

How: the emulator logs every write and flush its guest sends to the data
disk; `android/storage/cutlog.py` rebuilds the disk as a cut at any log
position would have left it, repairs it as the tablet would (`e2fsck -p`),
checks it again (`e2fsck -fn`), and compares what is on it with what had
been promised.  Two models: *ordered* (every write sent is there) and
*volatile* (only what a completed flush covers is certain; each later
write is kept or lost at random).  Evidence:
`/mnt/development/SlateAndroid/storage-test/`.

**A synthetic workload** (420 operations on 120 files: write to a
temporary name, fsync, rename, fsync the directory, then a line in a
manifest, fsynced; 75 MiB of writes, 2447 flushes):

| file system as mounted | cuts | repaired by `e2fsck -p` | disk wrong after repair |
|---|---|---|---|
| ext4, `noatime,nosuid,nodev` (the launcher's), ordered | 295 | 295 | **0** |
| the same, volatile | 295 | 295 | **0** |
| *control:* `nobarrier` (flushes never sent), volatile | 291 | 176 | **195**, of which 115 beyond automatic repair |
| *control:* a workload that never syncs, ordered | 184 | 184 | **104** (file system sound; files the manifest names are not there or not whole) |

"Wrong" means: the manifest is not a prefix of the expected one, or a
file is not exactly the version the manifest vouches for, or a file holds
anything but one complete version of itself.  The two controls are there
to show that the check can fail: it does, for the two reasons it should.

**Android itself** (`android-run.sh`: a first start on an empty disk, five
quiet minutes, two applications installed from the project's APK store, a
settings change, 45 s, then the machine stopped without a shutdown):

| window | model | cuts | repaired | disk wrong |
|---|---|---|---|---|
| the first start | ordered | 292 | 292 | **0** |
| the first start | volatile | 292 | 292 | **0** |
| the installs and the settings change | ordered | 304 | 304 | **0** |
| the installs and the settings change | volatile | 304 | 304 | **0** |

"Wrong" here: Android's package list (or its backup copy) is not whole
XML; a test package is registered but its APK is absent or is not the
file that was installed; a settings file is not whole; a database fails
SQLite's integrity check (10,212 checks in full; 1,683 more, on databases
that use sort orders only Android's SQLite has, checked for header and
schema only).  Across the install window the cuts found 0, 1 or 2 of the
test packages registered, never a registered one without its APK.

**Android started on six of those disks** (`boot-check.sh`; every write
up to the cut kept):

| cut at log entry | what was happening | boots | puzzles app | browser app | settings change |
|---|---|---|---|---|---|
| 2000 | the first start | yes, 51 s | -- | -- | -- |
| 3700 | install 1 under way | yes, 74 s | absent | absent | absent |
| 3790 | install 1 just done | yes, 74 s | **present** | absent | absent |
| 3900 | install 2 under way | yes, 61 s | present | absent | **present** |
| 4000 | install 2 done | yes, 62 s | present | **present** | present |
| 4067 | the end | yes, 61 s | present | present | present |

No fatal exception and one start of the system server in each: an
interrupted install is simply not there afterwards, a finished one is.

**The launcher** (`fsck-test.sh`, emulator): on a disk that only needed
its journal replayed, `e2fsck -p` mended it and `/data` was mounted from
it; on one of the `nobarrier` control's disks that `e2fsck -p` gives up
on, `/data` was not mounted, Android started in memory, and `slate-android
status` says `data: IN MEMORY -- the image could not be mended`.

### 11.4 What Android writes: the budget for whatever is underneath

From the same log (emulator; the iPad's build of the same image):

| step | written to `/data` |
|---|---|
| a first start on an empty disk | 43.0 MiB |
| five minutes with nobody using it | 0.5 MiB |
| installing a 10.1 MiB application | 19.4 MiB |
| installing a 6.1 MiB application | 23.6 MiB |
| two settings changed | 0.2 MiB |

Writes between flushes: one, typically; 31 at most.  Android syncs almost
everything it writes, so a store underneath cannot count on gathering
writes for long, and one that makes a flush expensive will be felt.

### 11.5 What this does and does not show

Shows: with a device underneath that carries out the flushes it
acknowledges, ext4 as the launcher mounts it brings Android's `/data`
back correct after a cut at any of 1,782 sampled moments, under the
harsher model too; Android's own records stay consistent with each other;
and when repair is impossible the tablet would still start.

Does not show:

- anything on the iPad.  All of it is the emulator: another CPU, a
  virtual disk.  The launcher's change is in the repository, **not in the
  bundle the tablet starts**; it goes there with the next verified bundle;
- a device that lies about a flush, tears a single write, or returns
  wrong data later.  The `nobarrier` control shows how bad the first of
  these is; none of them can be designed away from above;
- a cut during the repair itself, or repeated cuts on the same disk;
- applications in use at the cut (a game's save, a download);
- any file system but ext4 (F2FS is not in this kernel);
- one run of each kind: the samples are many, the workloads are two.

### 11.6 Where that leaves the goal

| | standalone? | touches iOS's side? | state |
|---|---|---|---|
| the computer on the cable | no | no | **works today**, persistent; the design above is what runs on it |
| a seed refreshed from a docked session | carries the result away from the dock | iOS writes one file on System | **works today**, bounded by System's free room (about 10 MiB with six dictionaries kept) |
| USB storage, the home network | no (optional extras) | no | not built; both would sit under the same design |
| a container on the tablet's flash | **yes** | a flash write by Slate OS | **blocked**: not approved, and inside the owner's terms it cannot be validated beyond what section 10 records |
| Slate OS with the flash to itself (no iOS) | yes | iOS erased; the start through iOS goes with it | not proposed: it removes the recovery and boot mechanisms the owner wants kept |

No physical storage modification is proposed.  The decisions that would
change the picture are the owner's: more room on System for a larger
seed (each removal there is a change to iOS), or a different rule for the
flash.

(Later the same day the owner approved developing a flash writer in
simulation.  That work did not start: section 12 says why, and what
whoever resumes it will need.)

### 11.7 A container in ranges that iOS reserved (iPad read-only, then emulator; 2026-12-06)

The owner asked whether iOS could allocate Android's data image and what
Linux would then need. The research note is
`/mnt/development/SlateAndroid/review/IOS_MANAGED_STORAGE_RESEARCH.md`;
this is what was measured.

**On the iPad, in jailbroken iOS, nothing installed.** One test file of
1 GiB on Data (`/private/var/slate-test/container.img`, the approved
cost; still there):

| | |
|---|---|
| written by iOS with plain `dd` | 18.9 MB/s |
| its block ranges, read through iOS's raw device and the file system's own tables (`ipad-runs/20261206-storage/hfsx.py`; only the entries on the path to our file are read) | **15 ranges**, 1 MiB to 354 MiB, spread over 1.21 GiB |
| the same list after a restart of iOS with a 40-minute Slate OS session in between | **identical** |

**In the emulator, synthetic data** (`android/storage/range-test.sh`,
`dmrange.c`, `guest-range.sh`, `cutlog.py check --ranges`): those 15
ranges at a quarter of their size on a 312 MiB volume of random bytes,
ext4 inside them through one mapped device, a clean/dirty marker in the
container's first 1 MiB, two sessions.

| run | writes outside the ranges | cuts | disk wrong |
|---|---|---|---|
| ordered | 0 of 3,272 | 148 | **0** |
| volatile | 0 of 3,272 | 148 | **0** |
| every position around the marker changes, both models | | 50 | **0** (marker "clean" 5 times, each on a file system needing no repair) |
| *control:* one range withheld from the list | 1,327 reported | 6 | 6 |
| *control:* marker set to clean 40 operations early | 0 | 148 + 148 | **15 + 15** ("the marker says clean and the file system needs repair") |

"Wrong" here adds three conditions to section 11.3's: a byte outside the
ranges differs from the volume as it was, the marker cannot be read, or
the marker says clean on a file system that needs repair.

What this shows: the two layers that would sit between Android's file
system and a flash driver (only our own blocks; a marker the launcher
can trust) can be built and hold under power cuts **on a disk that keeps
what it is told**. What it does not show is anything about the flash:
section 12 is unchanged, and the writer stays disabled. Not done: the
read from Linux of the reported blocks. The read-only flash reader the
standalone start uses was not active in this cable session (the store
came from the computer), it serves the System partition, and it was not
changed or extended for this.

## 12. The native storage driver: unresolved, and how to resume (2026-12-04)

This section is a hand-over.  It records where persistent internal
storage stands for Alpha 0.1, what the missing piece has to do, what is
already known and tested around it, and what is still unknown.  It does
not contain a design for the missing piece.

### 12.1 Status

- **Alpha 0.1 has no persistent internal storage.**  Standalone, `/data`
  is memory laid over a read-only seed (9a): applications installed,
  settings changed and files saved in a session are gone at the next
  start.  On the cable, `/data` is an ext4 image on the computer and
  everything is kept.
- The owner approved, on 2026-12-04: "investigating and developing native
  flash write support for Slate OS", with the conditions "Develop and
  validate the storage driver using simulated hardware and synthetic data
  first.  Include safeguards against corruption, interrupted writes and
  accidental damage to existing iOS partitions.  Preserve the current
  working installation and verified NAND backup.  Once development and
  simulation testing are complete, present a staged physical testing
  plan, including risks and recovery options, before performing the
  first physical flash write.  Do not remove iOS, repartition the device
  or modify the bootloader at this stage."
- **That development was not carried out.**  The assistant doing this
  work was stopped by its own safety system three times on this subject
  in one session (deriving hardware keys and decrypting Apple firmware;
  the internals of iOS's flash layer; then the writer itself) and did not
  continue by other wording.  Nothing was written to the flash.  The
  approval above stands for a later session or another developer; no
  physical write has been approved by anyone.
- The same day the owner set aside "destructive flash modifications" and
  the untether for the Alpha.

### 12.2 What the driver must provide (requirements)

From the owner's conditions and from sections 10 and 11:

1. **A block device of a few GiB** that `/data` (ext4, 11.2) can sit on,
   present whenever Slate OS runs, with no computer, network or accessory.
2. **An honest FLUSH.**  The one thing the layers above depend on: when
   a flush returns, everything written before it survives a power cut.
   With it, 1,782 simulated power cuts left no wrong disk; without it
   (the `nobarrier` and no-fsync controls) two thirds did (11.3).
3. **Power-cut safety of its own state.**  A cut at any moment leaves the
   device readable, with every flushed write intact, without a repair
   tool.  The battery cannot be pulled, but a hard reset (Power + Home)
   and a kernel panic are both power cuts as far as storage goes.
4. **No damage to iOS, by construction and by check.**  iOS's System and
   Data, the partition table and the boot chain stay byte-for-byte what
   iOS left, and iOS must still start and still find its own storage
   consistent afterwards.  "By check" means a refusal to write anywhere
   that was not positively identified as the driver's own, every time,
   not once at installation.
5. **Wear and bad blocks.**  The budget is in 11.4 (a first start writes
   43 MiB, an idle hour about 6 MiB, an application install about twice
   its size).  The flash has 18 block groups with a retired block already
   and a P/E history from years of iOS (9, 10.2).
6. **Validation before hardware.**  Every rule the driver relies on
   demonstrated on simulated hardware with synthetic data, then against
   the verified image read-only, before the staged physical plan is
   presented.  The rig in `android/storage/` is the acceptance test for
   everything above the driver and takes any block device.
7. **A way back.**  The plan for the first physical write has to say how
   the tablet is recovered if it goes wrong.  Today that is a restore of
   iOS 9.3.5 through iTunes while Apple still signs it for this model
   (checked on ipsw.me on 2026-12-04, not tried) -- which erases the
   owner's iOS data.  The flash image of 2026-12-03 is a record, not a
   backup that can be written back.

### 12.3 What exists

| | where | state |
|---|---|---|
| reading the flash from Slate OS (a block device of iOS's System, read-only, user space) | `android/nand/k93nand` | on the iPad at every standalone start; 8.9 MB/s |
| a full image of the flash, read twice, with its checks | `ipad-runs/20261203-nandfull/` (not in git: the owner's data) | verified |
| what that image shows about the layout, offline | section 9, 10.2; `android/nand/k93image.py`, `k93ftl.py` | read-only findings, with their exact counts and their unknowns |
| the limit of iOS's own file-system interfaces | 11.1 | documented: no route that way |
| the design above the driver (ext4, repair before mount, fall back to memory) | 11.2; `android/target/slate-android` | emulator: tested; iPad: the repair path is in Alpha 0.1's launcher (see the development log for what was run on hardware) |
| power-cut testing of everything above the driver | `android/storage/` | 1,782 cuts, 0 wrong disks; controls fail as they should |
| what Android writes | 11.4 | measured in the emulator |

### 12.4 Hardware limits

- 16 GiB of PPN flash on four dies behind the SoC's flash controller; no
  kernel driver on this board, so the flash is driven from user space, a
  page at a time (9).  That costs CPU and holds reads to 8.9 MB/s; a
  writer in the same style would be slower still.
- The whole device is iOS's: one partition table, System (plaintext,
  about 10 MiB free) and Data (encrypted per file and per block with
  keys held by the hardware, which the owner has put off limits).  There
  is no unallocated space.  So room for Slate OS means one of: space
  inside a partition iOS owns, which only iOS's own layers describe; or
  a change to the partition table, which is not approved.
- 512 MB of RAM is why `/data` in memory is bounded at 256 MB and why it
  competes with applications (the development log, 2026-12-04).
- There is one tablet.  Nothing can be tried on a spare first.

### 12.5 What is still unknown or unsolved

- Parts of the on-flash format iOS maintains are not understood (10.2
  lists them with counts: the last 16 bytes of a page, fields of the
  records that are right in most groups and not all).  A reader can
  tolerate that.  A writer cannot be shown safe while they stand, and
  the owner's terms rule out the two ways of settling them that 10.5
  named.
- Whether iOS tolerates anything on its flash that it did not write
  itself is untested and cannot be tested in simulation alone.
- Encryption of Data makes "a file inside Data" unreadable from Slate OS
  without the keys (R in 10.3, closed).
- No power-cut behaviour of this flash under a third-party writer is
  known: which page states a cut can leave, and how they read back.
- Recovery after a failed first write has never been rehearsed, and the
  rehearsal itself (a restore) destroys what it would protect.

### 12.6 How to resume

1. Read 9, 10, 11 and this section; run `android/storage/README.md`'s
   tests to see the rig work.
2. Decide the route with the owner first, because each needs a different
   approval: a region iOS does not manage (repartitioning: "not at this
   stage"), or coexistence inside iOS's layout (the unknowns of 12.5), or
   a supported driver from elsewhere if one appears for this controller.
3. Build the device model before the driver, with synthetic data, and
   make requirement 2 and 3 tests the first ones written.
4. Present the staged physical plan (12.2, item 7) and wait for the
   owner's word before any write.  Until then the launcher's
   `STORE_KIND=flash` stays read-only, as it is.

Optional storage that needs none of this (the computer on the cable; a
volume on the home network, section 8) remains available and is not a
substitute for the goal.
