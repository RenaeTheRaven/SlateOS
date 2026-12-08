# Unsigned code at power-on on the K94 (A5, S5L8940) -- research, 2026-12-08

Goal: our code running from power-on with no computer and no iOS in the way,
instead of today's chain (iOS 9.3.5 + untether -> `linux` -> kloader ->
patched iBEC -> Linux from System).

## Options found

| Route | Where it runs | Untethered? | Fits the K94 today? |
|---|---|---|---|
| checkm8 (boot ROM, CVE-2019-8900) | DFU, before LLB | no: host each boot; on A5 an Arduino + USB Host Shield or a Pi Pico (checkm8-a5) | no: needs a host every boot |
| iH8sn0w's A5 iBoot exploit (2012) | iBoot | claimed | never released |
| iOS 5 HFS heap overflow (p0sixninja) | iOS 5 iBoot | yes | needs iOS 5 SHSH blobs: none saved |
| De Rebus Antiquis (xerub), iOS 7 iBoot | iBoot HFS+ driver | yes (powdersn0w) | needs iOS 7.1.x SHSH blobs for this ECID: none saved |
| **DRA v6** (synackuk), iOS 6 iBoot | iBoot HFS+ driver | **yes** | **yes**: iOS 6.1.3 (10B329) OTA is still signed for iPad2,2 (api.ipsw.me, 2026-12-08), and synackuk's repo has a ready target `payloadGenerator/targets/iPad2,2/10B329` |

## DRA v6, how it works

- The bug: iBoot's HFS+ `ReadExtent()` recurses without bound when an
  Extents Overflow extent exceeds the extent density, so the stack runs down
  over the heap and DATA.  Fixed in iOS 8; present in the iOS 6 and 7 iBoots.
- Trigger: a crafted HFS+ image on iOS's System partition, reached through
  the NVRAM variable `boot-ramdisk` (the iPad2,2 target: `/a/b/c/disk.dmg`).
  iBoot opens it at every boot: persistent, no computer.
- The iPad2,2 payload (`payload.S`): resets SP, disables interrupts, turns
  iBoot's signature checks off, points the `fsboot` handler at the diags
  handler, and has that load the firmware-area image tagged `ibob` instead of
  `diag`; then `nettoyeur` restores iBoot's DATA and iBoot restarts.  So the
  signed 6.1.3 LLB + iBoot stay in place and run whatever `ibob` holds,
  unsigned.  powdersn0w / Legacy iOS Kit put the target iOS's iBoot there
  (any iOS up to 9.3.5 on the iPad 2).
- For Slate OS, `ibob` would be our own stage instead: the patched iBEC that
  loads /kernelcache from System (today's `upgrade` path), or a chooser that
  starts Linux or iOS.

## Costs and risks

- A full restore: Legacy iOS Kit builds a custom IPSW (signed 6.1.3 OTA
  bootchain, DRA ramdisk, the target iOS).  It wipes the NAND's user data:
  iOS's Data and, very likely, the Linux area (back both up; the area backup
  of 2026-12-08 is in ~/Backups/k94-area-2026-12-08).
- The Legacy iOS Kit wiki: iPad 2 cellular (this iPad2,2 is GSM) support is
  "experimental and may have very low success rates booting".
- Below iOS 9 targets need the Clear NVRAM step.
- Recovery if it fails: DFU is in the boot ROM and iOS 9.3.5 is still signed,
  so a normal restore to 9.3.5 always works (data lost, not the device).
- Development of our own `ibob` stage: synackuk worked with a UART cable
  (30-pin) and a bootchain exploit for debugging; for the iPad 2 we have
  kDFU, the 12H321 keys and the Unicorn-based iBEC tests already.

## Sources

- checkm8: https://theapplewiki.com/wiki/Checkm8_Exploit ,
  https://github.com/synackuk/checkm8-a5
- iH8sn0w 2012: https://www.iclarified.com/38017/ih8sn0w-discovers-iboot-exploit-making-a5x-devices-jailbreakable-for-life
- DRA write-up: https://xerub.github.io/ios/iboot/2018/05/10/de-rebus-antiquis.html
- DRA v6: https://github.com/synackuk/De-Rebus-Antiquis-v6 (GPL-3.0),
  https://github.com/LukeZGD/Legacy-iOS-Kit/wiki/DRA-v6
- powdersn0w: https://github.com/LukeZGD/Legacy-iOS-Kit/wiki/powdersn0w
- Signing status: https://api.ipsw.me/v4/device/iPad2,2?type=ota

## Our own tools instead of a restore (2026-12-08)

- Signing our own LLB/iBoot is out: the boot ROM checks LLB's RSA signature
  against Apple's root and this ECID's ticket, LLB checks iBoot the same
  way; keys we hold only decrypt.  A NAND write of an unsigned LLB ends in
  DFU.
- The firmware area is plain img3s in blocks 0-21 (raw backup
  ~/Backups/k94-nand-2026-12-08, chip0 die0): `illb` (LLB), `cert`, `SCAB`,
  `ibot` (iBoot-2817.60.2 = 9.3.5), `chg0/1`, `bat0/1/F`, `logo`, `recm`,
  `dtre`, `glyP`.  k94prog can write these blocks.
- So DRA v6 might be installed without a restore: a personalized 6.1.3 OTA
  ticket (still signed), the 6.1.3 LLB + iBoot and an `ibob` image written
  into the firmware area, DRA's trigger on System, `boot-ramdisk` set -- iOS
  9.3.5, its data and the Linux area kept.  Not done by anyone publicly this
  way; an inference.  A wrong write = DFU = restore (wipe), unless a pwned
  DFU (checkm8-a5 on a Pi Pico) lets us rewrite the boot blocks from backup.
- Our own iBoot bug (8.4.1 / 9.3.5 / 6.1.3 bootchains are signed): reachable
  surfaces at power-on are HFS+ on System, img3 parsing before the signature
  check, NVRAM, logos.  Unicorn harness (tests/test-pcless-ibec.py) could
  fuzz them.  Weeks to months, no guarantee.
