# Power: tools

`power-probe.sh` runs on the iPad in the outer Linux and reads the
battery gauge through five phases with the cable out: screen on; asleep;
Wi-Fi off; CPU1 offline; Android's processes stopped. It puts everything
back and writes `/run/slate-power-probe.txt`.

How to run it, and what the phases are for: POWER_MANAGEMENT.md at the
top of the repository, sections 4 and 6.

Run once on the tablet, 2026-12-05: POWER_MANAGEMENT.md section 4. The fifth phase is off unless `STOP_ANDROID=1`.

`standby-probe.sh` is the next one: Android stopped, backlight out, cable
out, then one block switched per phase (the GPU's three states, the SoC's
performance state, the panel link, the panel's supply, Wi-Fi, Bluetooth,
unused ports' clocks, the USB core's clocks last). It works on the
registers by hand through `pm` (`pm.c`: one 32-bit word of physical
memory read or written; build it for the tablet and put it in `/root`).
Written 2026-12-05; **it has not yet run to the end** (POWER_MANAGEMENT.md
section 8 says why). Its header lists what is deliberately not in it.
