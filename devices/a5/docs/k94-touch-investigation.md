K94 touch digitizer investigation — 2026-12-07
================================================

Hardware: iPad2,2 (K94AP), Z2F13,2 digitizer over SPI1
Firmware version at 0x10008ffc: 0x5a02002a
Firmware SHA256: 71bf5e8266db64f83ae61d1e97d200604937f54ea72941b8ffdb54c124081190
  (identical to K93's — same binary on both boards)
PMU: D1946, 32 kHz clock via PMU GPIO0 (register 0x61, mode bits 7:5 = 010 → 0x51)
SoC: S5L8942X (32nm die shrink of K93's S5L8940X)


GPU status (Verified)
---------------------
Mesa 26.1.8 SGX543MP2 Gallium driver loads for Android apps (uid >= 10000).
GL_RENDERER = "PowerVR SGX543MP2", GL_VERSION = "OpenGL ES 2.0 Mesa 26.1.8".
System processes use SwiftShader (by design, via ro.slate.egl / ro.slate.app_egl).


Working z2-boot command for K94
-------------------------------
    z2-boot -Z -F 0x18da -E 0x10001800 -d -a 21 \
            -b 9f0b0b02 -c /lib/firmware/mtcal.bin /tmp/K94.mtprops

Key difference from the K93 init script: NO `-C 0x1000c000`.
The K93 script uses `-C 0x1000c000` (calibration download address override),
but that address prevents the K94 digitizer from starting its scan (0 frames).
The default address 0x10009000 produces 1 frame.


What works
----------
- Firmware upload: accepted (ack 4bc1)
- Calibration sequence: accepted (ack 4969)
- EXECUTE: firmware starts, device info responds (family 13, max packet 4066)
- performCalibSeq Z2 path: fll-mval 0x18da written to 0x10001c04
- PMU 0x61 = 0x51 (correct 32 kHz clock mode)
- Post-boot commands: device info (e2), report get/set all work
- Report dump (-R): 105 reports answered, all consistent
- GPIO 21 (ATTN): configured correctly as input, IRQ active-low, falling edge


What does NOT work
------------------
The digitizer generates exactly 1 frame after EXECUTE and then goes silent.
On K93, z2-boot.c says "a dozen ATTNs" fire after EXECUTE; on K94 we get zero.
The single frame appears at the start of the poll phase (before READY or after),
then no further ATTN assertions occur. The IRQ count stays constant.

This is CONSISTENT across all tested configurations:

  Tested and ruled out                          Result
  ─────────────────────────────────────────────────────────
  Default cal addr (0x10009000, no -C)          1 frame
  K93 cal addr (-C 0x1000c000)                  0 frames
  No calibration file (omit -c)                 1 frame
  Direct pad monitoring (-S, bypass kernel)     1 frame
  Additional PMU LDOs (-M 21:02:02 22:06:06)   1 frame
  Skip post-boot dialogue (-q, no bf/af)        0 frames*
  Different bf values (9b0b0b02)                1 frame
  Settle after EXECUTE (-s 500)                 1 frame
  Drain boot messages (-w 3)                    1 frame in drain, 0 after
  Skip bf/af only (-B)                          1 frame in drain, 0 after
  Wake command before boot (-W)                 1 frame
  Operating modes 0,1,2,3 (-o 0,1,2,3)         1 frame total (mode 0 only)
  N1 calibration path (no -Z, clk32-clock-en)   1 frame
  Full power cycle (PMU LDO+clk off 5s)         1 frame

  * -q skips bf/af AND device info, so the 0 is expected (no scan trigger)


Root cause: 32 kHz reference clock
-----------------------------------
The firmware starts, generates one boot notification frame, and cannot
sustain continuous scanning.  This is classic FLL-cannot-lock behavior:
without the external 32 kHz reference, the scan loop runs once from an
internal oscillator and stalls.

The 32 kHz clock path on K93/K94:
  PMU D1946 register 0x61 (GPIO0 config)
   → mode bits 7:5 = 010 → 32 kHz output
   → physical pin on PMU package
   → PCB trace
   → touch controller Zephyr2 clock input

We have verified:
  ✓ PMU 0x61 = 0x51 (kernel regulator enables bit 0x40 at Z2-OPEN, ret=0)
  ✓ GPIO63 stuck at 0 (expected: K93/K94 clock is PMU-direct, not SoC GPIO)
  ✓ Firmware accepts commands (SPI bus works at 5 MHz)
  ✓ Firmware binary is identical to working K93 firmware

We CANNOT verify (need oscilloscope or logic analyzer):
  ? Does PMU GPIO0 actually output 32 kHz on this S5L8942X board?
  ? Is the PCB trace from PMU GPIO0 → touch controller intact?
  ? Does the S5L8942X (32nm) PMU variant behave the same as S5L8940X (45nm)?


Possible causes
---------------
1. **PMU GPIO0 not outputting clock on S5L8942X.**
   The S5L8942X is a die shrink; the PMU (D1946) is external and should be the
   same chip.  But if Apple used a different PMU revision on K94 boards, the
   GPIO0 32 kHz mode might need different initialization.  The K93 bringup doc
   says "every other mode tried left the firmware dead (4f81)" — only 0x51
   works.  We get 0x51 and the firmware doesn't die (it responds), but the
   scan doesn't sustain.

2. **This specific iPad's hardware defect.**
   The 32 kHz trace might be damaged (solder joint, via, etc.).  iOS touch
   presumably worked before jailbreaking; if the user can still boot into iOS
   and touch works there, this is ruled out.

3. **Missing PMU oscillator enable.**
   The D1946 might need a separate register to enable its internal 32 kHz
   oscillator before GPIO0 can output it.  Registers 0x50-0x5f are in the
   clock/oscillator region; we haven't tried modifying them.

4. **K94 needs the cal address 0x1000c000 for CONTINUOUS scan.** — RULED OUT
   With 0x10009000 we get 1 frame; with 0x1000c000 we get 0 frames.
   Extracted the K94 iOS 8.4.1 kernelcache (12H321) PRELINK_INFO:
   the K94 personality (`AppleMultitouchSPI - Z2,K94`) uses EXACTLY the
   same `cal-dl-addr = 0x1000c000` and `fll-mval = 0x18da` as K48 and K93.
   All three Z2 personalities (K48, K94, J1) reference the same value.
   The K93 bringup doc confirms 0x1000c000 works on K93.  The fact that
   it DOESN'T work on our K94 while both boards share the same firmware
   and the same personality data points to hardware, not software.


Extracted K94 iOS kext personality (2026-12-07)
-----------------------------------------------
Source: kernelcache.release.k94 from iPad2,2_8.4.1_12H321_Restore.ipsw
Kext:   com.apple.driver.AppleMultitouchSPIZ2F13 (prelink load addr 0x806e5000)
Path:   __PRELINK_INFO segment, IOKitPersonalities → "AppleMultitouchSPI - Z2,K94"

  IOClass:                      AppleMultitouchZ2SPI
  IONameMatch:                  multi-touch,k94
  mt-merge-personality:         Z2F13,2
  cal-dl-addr:                  0x1000c000 (IDREF → K48 definition)
  fll-mval:                     0x18da     (IDREF → K48 definition)
  touch-size-id:                0x3
  parser-type:                  0x1
  parser-options:               0x10
  AutomaticallySetOperatingMode: true
  HIDServiceSupport:            true
  fw-execute-addr:              NOT in personality (hardcoded in driver)

Comparison (all from K94 kernelcache 12H321):
  K48 (Z2F13,1): cal-dl-addr=0x1000c000  fll-mval=0x18da
  K94 (Z2F13,2): cal-dl-addr=0x1000c000  fll-mval=0x18da  ← identical
  J1  (Z2F13,3): cal-dl-addr=0x1000c000  fll-mval=0x189c  ← only J1 differs


Next steps
----------
1. ~~Extract K94 kernelcache `cal-dl-addr`~~ — DONE (0x1000c000, same as K93)
   iOS uses the SAME cal-dl-addr for K94 that K93 uses.
   We already know -C 0x1000c000 gives 0 frames on our K94.
   Conclusion: the cal address is NOT the problem.

2. **Boot iOS and test touch**: confirm touch works under iOS 9.3.5 on this
   iPad.  If it does, the hardware is fine and we have a software issue.  If
   it doesn't, the hardware is defective.

3. **Logic analyzer / oscilloscope**: measure PMU GPIO0's output during a
   working iOS boot vs our Linux boot.  This definitively answers whether the
   32 kHz clock is present.

4. **PMU register exploration**: try different values in the 0x50-0x5f range
   (the PMU's clock/oscillator region) to see if any affect touch scanning.
   CAUTION: writing unknown PMU registers can damage the device.

5. **Modify z2-boot to NOT release download at EXECUTE**: the K93 doc says
   the firmware "falls back into HBPP" when download is held.  But maybe on
   K94, download needs to stay asserted for the firmware to maintain scanning.
   This contradicts the K93 doc but hasn't been tested.

6. **Ask upstream**: the SlateOS developer (bradysam121-art) has K93 hardware.
   Ask if they can test K93 touch WITHOUT `-C 0x1000c000` to see if it also
   gets only 1 frame (would prove the cal address is essential, not optional).


p105-stage2 changes needed for K94
-----------------------------------
- `cascadia-board` returns "unknown" for K94 — needs K94 recognition
- Touch init (line 275-295) has no K94 case — add one with correct cal address
- `make_overlay_k93()` expects K93.mtprops but K94 builds K94.mtprops
  (commit 37f7012 added a symlink workaround)
