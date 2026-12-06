#!/bin/sh
# Slate OS, Android edition: what each block costs with the tablet dark,
# measured on the battery with the cable out.
#
# Runs in the outer Linux on the iPad.  It STOPS ANDROID FIRST (with the
# store on the computer, Android cannot outlive the cable), puts the
# backlight out, waits for the cable to come out, and then switches one
# thing at a time, reading the battery gauge through each phase.  Every
# switch is put back at the end of its phase.  These are experiments by
# hand on the registers (android/power/pm.c, built for the tablet, as
# /root/pm); what proves worth it goes into the drivers.
#
#   nohup /root/standby-probe.sh 100 >/dev/null 2>&1 &     (seconds a phase)
#   ... when the screen goes dark, pull the cable; put it back when the
#   screen lights up again (it shows the results as well) ...
#   cat /run/slate-standby-probe.txt
#
# AFTER IT THE SCREEN MAY STAY BLACK UNTIL A RESTART (2026-12-06: phase 6
# switches the panel off, and switching it on again by hand did not bring
# the picture back).  Tell whoever holds the tablet: put the cable back
# after 25 minutes whatever the screen shows.
#
# Needs a kernel with apple_sgx.idle_off_ms (POWER_MANAGEMENT.md, 7).
# Afterwards Android is not running: `slate-android start`, or restart.
#
# NOT in here, on purpose: the audio block's gate (froze the tablet),
# UART5's gate (the battery gauge), the touch driver's unbind (the driver
# no longer offers it; the digitizer's off and on is z2-boot ending and
# starting).  Phase 12 stops the USB core's clocks, after which the link to
# the computer did not come back without a restart: it runs only with
# USB_PHASE=1 in the environment.

PHASE=${1:-100}
PATH=$PATH:/usr/local/bin:/usr/local/sbin
OUT=/run/slate-standby-probe.txt
PM=/root/pm
B=/sys/class/power_supply/battery
USB=/sys/class/power_supply/apple-pmu-usb/online
BL=/sys/class/backlight/apple-pmu-wled/brightness
M=/sys/module/apple_sgx/parameters
NODE=/dev/dri/renderD128
SDIO_DEV=30000000.sdio
SDIO_DRV=/sys/bus/platform/drivers/sdhci-apple-s5l
GPIO=0x3fa00000          # pin n: +4n, bit 0 the output
DSIM=0x39500000          # the panel link: +0x08 clock control, +0x18 stream
PMGR=0x3f100000
GATES="0x3f1010fc 0x3f101100 0x3f101108 0x3f101110 0x3f101134"   # UART1 2 4 6, DWI

say() { echo "$*" >> $OUT; }
cable() { [ "$(cat $USB 2>/dev/null)" = 1 ]; }
gpu() { head -1 /sys/kernel/debug/apple-sgx/regs 2>/dev/null | grep -q "powered down" && echo down || echo up; }

gpu_down() { echo 3000 > $M/idle_off_ms; : < $NODE; usleep 4500000; }
gpu_up()   { gpu_down; echo "$1" > $M/clock_mode; echo 0 > $M/idle_off_ms; : < $NODE; usleep 1000000; }

perf()     { $PM $((PMGR + 0x300)) $1 w; }                      # 2 as booted .. 5 the slowest
dsi_off()  { $PM $((DSIM + 0x18)) 0x03000400 w; usleep 20000; $PM $((DSIM + 0x08)) 0x1bf80004 w; }
dsi_on()   { $PM $((DSIM + 0x08)) 0x9bf80004 w; usleep 20000; $PM $((DSIM + 0x18)) 0x83000400 w; }
panel_off() { dsi_off; usleep 20000; $PM $((GPIO + 4*143)) 0x602 w; usleep 20000; $PM $((GPIO + 4*145)) 0x602 w; }
panel_on()  { $PM $((GPIO + 4*145)) 0x603 w; usleep 50000; $PM $((GPIO + 4*143)) 0x603 w; usleep 150000
              $PM $((DSIM + 0x34)) 0x00001105 w; usleep 150000; $PM $((DSIM + 0x34)) 0x00002905 w; usleep 30000; dsi_on; }
wifi_off() { [ -e $SDIO_DRV/$SDIO_DEV ] && echo $SDIO_DEV > $SDIO_DRV/unbind; }
wifi_on()  { [ -e $SDIO_DRV/$SDIO_DEV ] || echo $SDIO_DEV > $SDIO_DRV/bind; }
bt_off()   { rfkill block bluetooth; }
bt_on()    { rfkill unblock bluetooth; }
gates_off() { for a in $GATES; do v=$($PM $a); $PM $a $(( (v | 0x300) & ~15 )) w; done; }
gates_on()  { for a in $GATES; do v=$($PM $a); $PM $a $(( (v & ~0x10f) | 0xf )) w; done; }
# the USB core's own clock gating, as its driver would do it with the bus idle
usb_off()  { $PM 0x36100e00 1 w; usleep 1000; $PM 0x36100e00 3 w; }
usb_on()   { $PM 0x36100e00 1 w; usleep 1000; $PM 0x36100e00 0 w; }

restore() { usb_on; gates_on; bt_on; wifi_on; panel_on; perf 2; echo 2 > $M/clock_mode; gpu_down; }

phase() {   # NAME
    cable && return 1
    usleep 10000000                                # the gauge settles
    n=0; sum=0; t=0
    while [ $t -lt $PHASE ]; do
        usleep 5000000; t=$((t+5))
        i=$(cat $B/current_now 2>/dev/null) || continue
        sum=$((sum + i)); n=$((n+1))
        cable && { say "$1: the cable went back in after $t s"; return 1; }
    done
    [ $n -gt 0 ] || { say "== $1: no reading"; return 0; }
    say "== $1: $((sum / n / 1000)) mA ($n readings, $(($(cat $B/voltage_now) / 1000)) mV, $(cat $B/capacity)%, GPU $(gpu))"
}

run() {
    gpu_up 1;                 phase " 1 GPU powered, clocks forced on (as Alpha 0.2 runs)" || return
    gpu_up 2;                 phase " 2 GPU powered, clocks gating themselves" || return
    gpu_down;                 phase " 3 GPU powered down -- the base for what follows" || return
    perf 5;                   phase " 4 base + the SoC's slowest performance state" || return;  perf 2
    dsi_off;                  phase " 5 base + the panel link stopped" || return;               dsi_on
    panel_off;                phase " 6 base + the panel in reset, its supply off" || return;   panel_on
    wifi_off;                 phase " 7 base + the Wi-Fi chip's controller unbound" || return;  wifi_on
    bt_off;                   phase " 8 base + Bluetooth blocked" || return;                    bt_on
    gates_off;                phase " 9 base + unused ports' clocks off" || return;             gates_on
                              phase "10 base again (drift)" || return
    perf 5; panel_off; wifi_off; bt_off; gates_off
                              phase "11 base + 4 to 9 together" || return
    [ "${USB_PHASE:-0}" = 1 ] || return 0
    usb_off;                  phase "12 as 11 + the USB core's clocks stopped" || return
}

: > $OUT
[ -w $M/idle_off_ms ] && [ -x $PM ] || { say "needs apple_sgx.idle_off_ms and $PM"; exit 1; }
say "standby-probe, $(date -u +%Y-%m-%dT%H:%M:%SZ), $PHASE s a phase, kernel $(uname -r)"
slate-android stop >> $OUT 2>&1
# the kernel's own standby (apple_pmu_wled.standby) would change the
# performance state under the phases: off for the run, put back after it
SB=/sys/module/apple_pmu_wled/parameters/standby
SB_WAS=$(cat $SB 2>/dev/null); [ -n "$SB_WAS" ] && echo 0 > $SB
say "Android: $(slate-android status 2>/dev/null | head -1); touch driver bound: $(ls /sys/bus/spi/drivers/apple-z2/ 2>/dev/null | grep -c spi); wlan0: $(cat /sys/class/net/wlan0/operstate 2>/dev/null || echo none)"
echo 0 > $BL
while cable; do usleep 2000000; done
say "cable out at $(cut -d' ' -f1 /proc/uptime) s uptime"
usleep 10000000
run
restore
say "restored at $(cut -d' ' -f1 /proc/uptime) s uptime: GPU $(gpu), perf state $($PM $((PMGR + 0x300))), USB clocks $($PM 0x36100e00), wlan0 $(cat /sys/class/net/wlan0/operstate 2>/dev/null || echo none)"
[ -n "$SB_WAS" ] && echo "$SB_WAS" > $SB
echo 1000 > $BL
{ printf '\n\n'; cat $OUT; } > /dev/tty0 2>/dev/null
