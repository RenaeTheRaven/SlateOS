# iPad 2 (K93AP) on iOS 9.3.5 (13G36): plan, temporary boot, recovery

Notes for an iPad2,1 that is still on its last iOS, 9.3.5 (13G36), and not
jailbroken.  [k93-bringup.md](https://github.com/rzxvx/Project-Cascadia/blob/8c1a982d254c6ddbd76b9976ea00c3c5480061c9/devices/a5/docs/k93-bringup.md) was tested on iOS 6.1.3
(p0sixspwn) and on 8.4.1 (EverPwnage). Neither K93 test was on 9.3.5.

## What the port depends on, and what does not care about the iOS version

- **The boot chain is always 12H321's** (iBSS and iBEC from
  `iPad2,1_8.4.1_12H321_Restore.ipsw`, patched on the host).  kloader
  replaces the running iOS with that iBSS, so the iOS version only has to
  give kloader tfp0.  **A downgrade is not needed for a RAM boot.**
- **The iOS version only matters for:**
  1. the jailbreak, which provides kloader's tfp0 and OpenSSH;
  2. `./cascadia k93 firmware`, which reads the touch, Wi-Fi and Bluetooth
     files and the panel calibration from the running iOS over ssh.  On 9.3.5
     the paths (`/usr/share/firmware/multitouch/K93.mtprops`,
     `/usr/share/firmware/wifi/4329c0/second.{bin,txt}`, `/usr/sbin/BlueTool`)
     have not been checked.  The Wi-Fi firmware may be a newer build than the
     4.221.122 `minioctl` that `patches/tree/0005` was written for;
  3. `tools/k93-pcless.sh`, which writes to System.  It is out of scope here.
- On the mini, kDFU from 9.3.5 worked for one user (#29).  On 9.3.6 with
  Carbon it stopped after the iBEC upload (#41).

## Jailbreak for 9.3.5 (A5): EverPwnage, step by step

The repository assumes EverPwnage (LukeZGD; see `tools/kdfu.sh` and
`tools/flash.sh`).  It covers iOS 7.0 to 9.3.6 on 32-bit devices, including
the iPad 2.  On 9.3.5 and 9.3.6 its "Install Untether" toggle (on by
default) installs staturnz's **iocaste** untether, so the iPad comes up
jailbroken after every reboot.  It modifies the iPad and needs the owner's
approval.

The IPA has already been fetched and checked:
`devices/a5/build/cache/everpwnage/EverPwnage-v2.0.3.ipa` (released
2026-11-18, 16,908,118 bytes, SHA-256
`09c4edf923bd78dba655a37af803d971c79096d21df3c81c12bf3f34ba0e8a80`,
the same as GitHub's).  It contains `iocaste.tar`.

0. **Before you start.**  Back up the iPad with
   `idevicebackup2 backup --full <dir>` and charge it above 50%.  It must
   never have been jailbroken with Pangu9, Pangu8, TaiG, PPJailbreak or
   wtfis: EverPwnage refuses those.  Remove any passcode during the
   jailbreak, then put it back afterwards.  Keep the iPad on Wi-Fi so that
   iOS 9 can verify the sideloaded app.
1. **Sideload the IPA.**  On Linux, the README recommends
   [Legacy iOS Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) (its
   "Sideload IPA" option) or PlumeImpactor.  Either signs the app with an
   Apple ID; a free one works, and its signature lasts 7 days, which only
   matters if you want to run the app again.
2. **Trust the app on the iPad.**  Go to Settings > General > Device
   Management (or Profiles) > your Apple ID > Trust.  The release notes
   warn that iOS 9 can fail "app verification".  If it does, check that
   Wi-Fi is up and try the trust again.
3. **Run it.**  Open EverPwnage, leave "Install Untether" on, and tap
   Jailbreak.  The iPad respringboards or reboots, and Cydia and Melder
   appear.  If it fails or panics, reboot and run it again: a failed run
   changes nothing that matters.
4. **OpenSSH.**  In Cydia or Melder, install `OpenSSH` (and nothing else
   is needed).  Check it from this computer:
   `python3 lib/usbmux.py connect 22` should print an `SSH-2.0` banner.
   Then run `ssh` (through the repository's helpers, password `alpine`),
   then `passwd`, so that root is not left on the default password.
5. **Reboot once** and check that the untether works: ssh answers with no
   app opened.

## Then: the first test boot (RAM only)

```bash
./cascadia k93 firmware     # reads touch, Wi-Fi, BT and calibration from iOS (read-only)
./cascadia k93 build        # rebuild, now with those files in the bundle
./cascadia k93 flash --kdfu # asks for sudo first (the host side of the USB link)
```

`flash --kdfu` copies kloader and the iBSS to `/tmp` on iOS (RAM, gone on the
next boot) and runs them.  When the screen goes dark, press Home once.  The
iPad comes back in DFU, then the iBEC and the bundle go up.  Watch for
`ssh root@fe80::93:ff:fe00:2%<interface>`, or the console on `/dev/ttyACM0`.

This combination has not been tested anywhere yet.  If kloader stops
after the iBEC upload, as happened with 9.3.6 and Carbon (#41), hold
Power + Home to get back to iOS: nothing was written.

## Build artifacts (2026-12-01, host-built, not yet booted)

| file | SHA-256 |
|---|---|
| `build/k93/firmware/iBSS.patched` (raw, `0e0000ea`) | `3ef013fa888083b809baede3faf4a0b5a5fdd92a2b09aaf33d63d5bcd679dc1a` |
| `build/k93/firmware/iBEC.patched.autogo.plain.dfu` (img3, no KBAG, CHIP 0x8940, BORD 0x4) | `1b82d6545654b0d5fba939ac51e56056ae5f2b016e3b993378b5a4635bf1e88d` |
| `output/staging-bundle.bin` (board k93, rebuilt with the firmware from iOS) | `81667470477d6d86da2dcb870d7dd8edef24ccb6ec010f84151663511a7e2741` |
| `output/staging-loader.bin` | `e5b41dd3c89d4e97fbafe6a00a868d530b970d73a2f033922e96e48c6dee106b` |
| `dtb/k93ap.dtb` | `6b5a831245fc700bbdf6233f580463447fb47524458a26e8f02967544fee5ea5` |
| `build/cache/kloader` (Legacy iOS Kit, pinned) | `bec212b4d99a1e3b9fa4add663fa884a2435045d1e47051415f4e26e197f8132` |

Rebuilding changes the kernel and bundle hashes, because of timestamps.

## Temporary boot (RAM only, iOS untouched)

```bash
./cascadia k93 firmware        # boot chain from the IPSW and files from iOS (ssh, read-only)
./cascadia k93 rootfs && ./cascadia k93 build
./cascadia k93 flash --kdfu    # kloader -> 12H321 iBSS -> plaintext iBEC -> bundle
```

Nothing is written to NAND.  The root is in RAM, or on this computer over
NFS.  The `reboot` command in Linux arms the watchdog, and the iPad comes back
in iOS by itself in 30 to 140 s.  Do not run `tools/k93-pcless.sh install`,
`nand-volume`, or any restore.

## Recovery, from mildest to strongest

1. **Linux is running:** `reboot` (watchdog), or the
   `pongo/k93_user_watchdog.S` helper with `--reset`.  The iPad returns to iOS.
2. **Dark screen after kloader:** press Home or Power once.  The handover
   happens on wake.  If USB does not come back within about 90 s, unplug and
   replug the cable.
3. **Hung anywhere (Linux, iBEC, Recovery, DFU):** hold **Power + Home**
   for about 10 s to force a reset.  Nothing in this route wrote to flash,
   so iOS boots normally.  The 9.3.5 untether re-jailbreaks it.
4. **iOS does not boot (only possible if something wrote to the NAND):**
   enter Recovery or DFU (Power + Home for 10 s, then release Power and keep
   holding Home for 10 s more) and restore **9.3.5**.  Apple still signs it
   for iPad2,1, so iTunes/Finder or `idevicerestore -l` works without blobs.
   A restore erases the user's data, so make a backup first:
   `idevicebackup2 backup <dir>`.
5. The A5 BootROM has checkm8, so it cannot be bricked by anything in this
   route.

Before any device step, record `ideviceinfo` and make an `idevicebackup2`
backup.

## What was done: Carbon, not EverPwnage (2026-12-01)

EverPwnage could not be installed: iOS 9 failed the Apple developer
verification.  The iPad was jailbroken with **Carbon** instead, with Cydia
and OpenSSH 6.7p1-13, and no permanent untether.  So after every reboot,
including Linux's watchdog `reboot`, iOS comes back **not jailbroken**,
and Carbon has to be run again before the next kDFU.

Carbon with kloader is the combination of issue #41 (an iPad mini on 9.3.6):
kloader ran, the iPad came back in DFU, and the iBEC upload ended in DFU
state 8, which the maintainer reads as the wrong iBSS answering.  Nothing was
written, and iOS came back.  If it happens here, keep the first-boot log and
the output of `python3 lib/appleusb.py query`.

ssh over USB: `~/.ssh/cascadia` is in `/var/root/.ssh/authorized_keys` and
`/var/mobile/.ssh/authorized_keys`, and `tools/ios-ssh.sh` now offers that key.

## Firmware from this iPad's iOS 9.3.5, checked

| file | from | SHA-256 | check |
|---|---|---|---|
| `K93.mtprops` (touch, `Z2F13,2`) | `/usr/share/firmware/multitouch/` | `71bf5e8266db64f83ae61d1e97d200604937f54ea72941b8ffdb54c124081190` | identical to 12H321's |
| `brcm/brcmfmac4329-sdio.bin` (Wi-Fi 4.221.139.0, `...-minioctl-...`, 2014-03-18) | `/usr/share/firmware/wifi/4329c0/second.bin` | `be184cd0f014b3f2c5a1f225f780d5abfb2e4777a77516b1507b21764f63f9a7` | identical to 12H321's |
| `brcm/brcmfmac4329-sdio.txt` (NVRAM, `macaddr=02:93:00:00:00:03` added) | `second.txt` | `3422ac1dd6c07d9c2b2254281d47af882c909b568acd1192e6b5f64839681c22` | identical to 12H321's apart from `macaddr` |
| `brcm/BCM4329C0.hcd` (BT patchram, "Olympic Second Module") | `/usr/sbin/BlueTool` | `92719ab538313a07aa76ebdd7c11ddef25bc22ee7b4de0567ab0c6697680d4e4` | identical to the one in 12H321's BlueTool |
| `keep/lib/firmware/mtcal.bin` (this panel's calibration, 1024 bytes) | the ADT's `multi-touch-calibration` | (not published: this iPad's own) | 388 non-zero bytes; this iPad's own |

12H321 is the set the second iPad 2 (iOS 8.4.1, 2026-11-15) ran with: touch,
Bluetooth, Wi-Fi scans.  Note that the Wi-Fi firmware is 4.221.139, not the
4.221.122 that `patches/tree/0005` describes; both are minioctl builds.

## Since then (2026-12-01): Cascadia UI at boot; ssh modes

- `./cascadia k93 build` now puts Cascadia UI ([ui/](../../../ui/README.md))
  into the RAM image.  Stage 2 starts it at the end of the boot; the console
  and fbkeyboard come back whenever it ends.  `CASCADIA_UI=off` leaves it
  out.  Booting that image needs Carbon again (it is semi-untethered) and
  `./cascadia k93 flash --kdfu`.
- The image's `/etc/dropbear` was 0775 (and `/root` in the local layer),
  from this computer's umask 002.  dropbear refuses root's key under a
  group-writable home or `.ssh`.  The layer is now packed with ssh's paths
  0700 / 0600 (`scripts/assemble.py`), the rootfs and the layer are made
  under umask 022, and the build fails if the archive's modes are wrong
  (`scripts/ssh-modes.py`, `tests/test-ssh-modes.py`).
