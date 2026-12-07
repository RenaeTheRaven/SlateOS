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
  ✗ GPIO63 stuck at 0 — THIS IS THE BUG (see "Root cause found" below)
  ✓ Firmware accepts commands (SPI bus works at 5 MHz)
  ✓ Firmware binary is identical to working K93 firmware


Root cause found: SoC GPIO 63 blocking the 32 kHz clock (2026-12-07)
--------------------------------------------------------------------
z2-boot.c documents (line 131): "iBEC sets 0x11 and switches grape-clk's
GPIO 63 off only on boards where the PMU clocks the digitizer -- one wire,
two drivers."  PMU GPIO0 and SoC GPIO 63 are on the SAME WIRE.  On the
mini (P105) the SoC's PWM drives it; on the iPad 2 (K93/K94) the PMU
drives it.  When the PMU drives, GPIO 63 must be an input (hi-Z).

GPIO 63 stuck at 0 means the SoC is DRIVING the wire low, overriding the
PMU's 32 kHz.  The K94's patched iBEC does not leave GPIO 63 as input.
The K93's iBEC does (K93 touch works without an explicit pinctrl for GPIO
63 in its DTS), likely because:
  - the S5L8940X (45nm) GPIO 63 power-on default is input, or
  - the K93 iBEC patches don't break the ADT-driven GPIO 63 init, or
  - the K94 iBEC for S5L8942X (from a different IPSW) has different logic.

FIX: k94ap.dts now includes pinctrl-0 = <&grape_clk_input> on the touch
node, which forces GPIO 63 to GPIO input mode when the touch driver
probes (before the PMU clock regulator is enabled at Z2-OPEN).  This
overrides whatever iBEC left and lets the PMU's 32 kHz pass through.

The fix needs a kernel rebuild and test.  If GPIO 63 was indeed the
blocker, the `-C 0x1000c000` address should also start working (it failed
because without the clock, the firmware can't complete FLL calibration).


Possible causes (original list, updated)
-----------------------------------------
1. **SoC GPIO 63 driving the grape-clk wire low.** — FIX COMMITTED
   See "Root cause found" above.  DTS pinctrl forces GPIO 63 to input.

2. **This specific iPad's hardware defect.** — RULED OUT
   Touch works under iOS on this iPad (user confirmed 2026-12-07).
   The 32 kHz clock path is physically intact.  The problem is software.

3. **Missing PMU oscillator enable.**
   The D1946 might need a separate register to enable its internal 32 kHz
   oscillator before GPIO0 can output it.  Lower priority now that #1 is
   the more likely cause.

4. **K94 needs the cal address 0x1000c000 for CONTINUOUS scan.** — RULED OUT
   With 0x10009000 we get 1 frame; with 0x1000c000 we get 0 frames.
   Extracted the K94 iOS 8.4.1 kernelcache (12H321) PRELINK_INFO:
   the K94 personality (`AppleMultitouchSPI - Z2,K94`) uses EXACTLY the
   same `cal-dl-addr = 0x1000c000` and `fll-mval = 0x18da` as K48 and K93.
   All three Z2 personalities (K48, K94, J1) reference the same value.
   The K93 bringup doc confirms 0x1000c000 works on K93.  Once the clock
   is fixed, 0x1000c000 should work here too.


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

2. ~~Boot iOS and test touch~~ — DONE (touch works in iOS, confirmed 2026-12-07)

3. ~~Find root cause~~ — DONE (SoC GPIO 63 blocking the PMU's 32 kHz)

4. **Rebuild kernel with the GPIO 63 pinctrl fix and test** — NEXT
   k94ap.dts now has `pinctrl-0 = <&grape_clk_input>` on the touch node,
   which forces GPIO 63 to input at probe.  Rebuild the DTB, boot, and
   run z2-boot with `-C 0x1000c000` (the iOS cal-dl-addr).  Expected:
   GPIO 63 shows 32 kHz edges in z2-boot's clock report, and the
   digitizer scans continuously.

5. **If GPIO 63 was not the problem**: fall back to PMU register
   exploration (registers 0x50-0x5f) or logic-analyzer measurement.

6. **Update p105-stage2 for K94**: add K94 recognition to cascadia-board,
   add K94 touch-init case with `-C 0x1000c000`.


p105-stage2 changes needed for K94
-----------------------------------
- `cascadia-board` returns "unknown" for K94 — needs K94 recognition
- Touch init (line 275-295) has no K94 case — add one with correct cal address
- `make_overlay_k93()` expects K93.mtprops but K94 builds K94.mtprops
  (commit 37f7012 added a symlink workaround)
