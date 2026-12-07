K94 touch digitizer investigation — 2026-12-07
================================================

Hardware: iPad2,2 (K94AP), Z2F13,2 digitizer over SPI1
Firmware version at 0x10008ffc: 0x5a02002a
PMU: D1946, 32 kHz clock via PMU GPIO0 (register 0x61, mode bits 7:5 = 010 → 0x51)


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
but that address prevents the K94 digitizer from starting its scan.
The default address 0x10009000 works.


What works
----------
- Firmware upload: accepted (ack 4bc1)
- Calibration sequence: accepted (ack 4969)
- EXECUTE: firmware starts, device info responds (family 13, max packet 4066)
- performCalibSeq Z2 path: fll-mval 0x18da written to 0x10001c04
- PMU 0x61 = 0x51 (correct 32 kHz clock mode)
- Poll phase: 1 frame (ea/eb) appears after EXECUTE


What does NOT work
------------------
After READY (kernel takes over), no new IRQs arrive on GPIO 21 (ATTN).
The digitizer generates exactly 1 frame after EXECUTE and then goes silent.
This happens regardless of:
  - Calibration present or absent
  - Direct pad monitoring (-S) vs kernel IRQ
  - Additional PMU LDOs (-M 21:02:02 -M 22:06:06)
  - Skip post-boot dialogue (-q)
  - Different bf values (9f0b0b02 vs 9b0b0b02)


Root cause hypothesis
---------------------
z2-boot.c line 1123-1129 releases download (SET_DL 0) immediately after
EXECUTE. The comment says "held after EXECUTE, the Z2F13 runs its firmware
for a moment and falls back into HBPP". So download IS released at EXECUTE.

Then READY also releases download (kernel line 523: gpiod_direction_output(dl, 0)).

The 1-frame-then-silence pattern suggests the firmware starts (1 frame) then
either:
  (a) the 32 kHz reference clock isn't reaching the chip (PMU GPIO0 → chip
      wiring issue specific to this K94 unit), OR
  (b) the firmware's FLL never locks because fll-mval or the scan parameters
      (bf value 9f0b0b02) are wrong for this firmware version (0x5a02002a), OR
  (c) the firmware needs a settle period after EXECUTE — z2-boot.c line 1137
      says "a transfer in the first few hundred ms leaves a Z2F13's SPI output
      bit-shifted for good (K93, 2026-11-09)" — the `-s` settle flag exists
      but we haven't tried it, OR
  (d) the ATTN GPIO (21) isn't wired to the chip's interrupt output on this
      particular K94 board (unlikely since we see 1 ATTN pulse).


Next steps to try
-----------------
1. Try `-s 500` (500 ms settle after EXECUTE) — the firmware may need quiet
   time before any SPI traffic, and the immediate post-boot commands may
   corrupt the SPI state.

2. Check if the kernel's IRQ is actually armed after READY:
     cat /proc/interrupts | grep apple-z2
     cat /sys/kernel/debug/gpio | grep 21

3. Try the z2-boot `-L` flag (if it exists) or add a loop that repeatedly
   sends SPI queries after READY to check if the chip is alive but not
   asserting ATTN.

4. Compare the working K93 init more carefully — the K93 init uses
   `-C 0x1000c000` which we've shown breaks K94. Does K93 touch actually
   work with that address, or does it work DESPITE it?

5. Check if the chip needs `clk32-clock-enable` (register 0x10003518 = 1)
   as the N1 calibration path does — the Z2 path doesn't set this.


p105-stage2 changes needed for K94
-----------------------------------
- `cascadia-board` returns "unknown" for K94 — needs K94 recognition
- Touch init (line 275-295) has no K94 case — add one WITHOUT `-C 0x1000c000`
- `make_overlay_k93()` expects K93.mtprops but K94 builds K94.mtprops
  (commit 37f7012 added a symlink workaround)
