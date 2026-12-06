#!/bin/sh
# Slate OS, Android edition: where the power goes while the tablet is asleep.
#
# Runs in the outer Linux on the iPad (busybox sh), Android up.  It waits
# for the cable to come out, then steps through phases with the screen
# off, switching one thing off per phase, and reads the battery gauge
# through each.  Everything it switches off it switches back on, and the
# whole run ends in a restart of nothing: Android is left as it was.
#
#   nohup /root/power-probe.sh 240 >/dev/null 2>&1 &     (seconds a phase)
#   ... pull the cable; put it back when the screen comes on again ...
#   cat /run/slate-power-probe.txt
#
# Nothing is written outside /run.  See android/power/README.md.

PHASE=${1:-240}
PATH=$PATH:/usr/local/bin:/usr/local/sbin
OUT=/run/slate-power-probe.txt
B=/sys/class/power_supply/battery
USB=/sys/class/power_supply/apple-pmu-usb/online
BL=/sys/class/backlight/apple-pmu-wled/brightness
A="slate-android shell"

say() { echo "$*" >> $OUT; }
cable() { [ "$(cat $USB 2>/dev/null)" = 1 ]; }

# CPU time not idle, as a percentage of both cores, over a phase
cpu_snap() { awk '/^cpu /{print $2+$3+$4+$6+$7+$8, $5+$6}' /proc/stat; }
irq_snap() { awk 'NR>1{n=0; for(i=2;i<=3;i++) n+=$i; print $1, n, $NF}' /proc/interrupts; }

# Android's processes: everything in init's PID namespace
android_pids() {
    ip=$(cat /run/slate-android/pid 2>/dev/null) || return
    ns=$(readlink /proc/$ip/ns/pid)
    for d in /proc/[0-9]*; do
        [ "$(readlink $d/ns/pid 2>/dev/null)" = "$ns" ] && echo "${d#/proc/}"
    done
}

phase() {   # NAME
    name=$1
    c0=$(cpu_snap); irq_snap > /run/pp-irq0
    $A 'cat /proc/[0-9]*/stat 2>/dev/null' 2>/dev/null | awk '{print $1, $2, $14+$15}' > /run/pp-t0
    n=0; sum=0; t=0
    while [ $t -lt $PHASE ]; do
        usleep 5000000; t=$((t+5))
        i=$(cat $B/current_now); sum=$((sum + i)); n=$((n+1))
        cable && { say "$name: the cable went back in after $t s"; break; }
    done
    c1=$(cpu_snap); irq_snap > /run/pp-irq1
    $A 'cat /proc/[0-9]*/stat 2>/dev/null' 2>/dev/null | awk '{print $1, $2, $14+$15}' > /run/pp-t1
    busy=$(echo "$c0 $c1" | awk '{b=$3-$1; i=$4-$2; printf "%.1f", 100*b/(b+i+0.001)}')
    say "== $name: $n readings over $t s, average $((sum / n / 1000)) mA, $(($(cat $B/voltage_now) / 1000)) mV, $(cat $B/capacity)%, backlight $(cat $BL), busy $busy% of two cores, cpus $(cat /sys/devices/system/cpu/online)"
    say "   interrupts a second (top 6):"
    awk -v s=$t 'NR==FNR{a[$1]=$2; next} {d=($2-a[$1])/s; if (d>=1) printf "     %7.1f %s %s\n", d, $1, $3}' /run/pp-irq0 /run/pp-irq1 | sort -rn | head -6 >> $OUT
    say "   Android's busiest processes (ticks of CPU in the phase):"
    awk 'NR==FNR{a[$1]=$3; next} ($1 in a) && $3-a[$1]>0 {printf "     %6d %s\n", $3-a[$1], $2}' /run/pp-t0 /run/pp-t1 | sort -rn | head -8 >> $OUT
}

: > $OUT
say "power-probe, $(date -u +%Y-%m-%dT%H:%M:%SZ), $PHASE s a phase, kernel $(uname -r)"
say "idle: CPU1 $(cat /sys/module/apple_smp/parameters/idle 2>/dev/null) (0 = powered down), governor $(cat /sys/devices/system/cpu/cpuidle/current_governor_ro 2>/dev/null), cpufreq $(ls /sys/devices/system/cpu/cpu0/cpufreq 2>/dev/null | wc -l) files"
say "store: $(slate-android status 2>/dev/null | grep -m1 -i store)"

say "-- Android before: wake locks, idle state --"
$A 'dumpsys power | grep -E "mWakefulness=|Wake Locks: size|_WAKE_LOCK|mHoldingWakeLockSuspendBlocker|mHoldingDisplaySuspendBlocker|mStayOn|mScreenOffTimeoutSetting"' >> $OUT 2>&1
$A 'dumpsys deviceidle | grep -E "mState=|mLightState=|mScreenOn=|mCharging="' >> $OUT 2>&1
$A 'dumpsys wifi | grep -m3 -E "Wi-Fi is|mScreenOn|curState"' >> $OUT 2>&1
iw dev wlan0 get power_save >> $OUT 2>&1

while cable; do usleep 2000000; done
say "cable out at $(cut -d' ' -f1 /proc/uptime) s uptime"
usleep 20000000                                   # the gauge settles

# off the cable Android's own screen timeout would end phase 1 early
TO=$($A 'settings get system screen_off_timeout'); TO=${TO:-60000}
$A 'settings put system screen_off_timeout 1800000'
phase "1 screen on, idle"
$A "settings put system screen_off_timeout $TO"

$A 'dumpsys power | grep -q mWakefulness=Awake && input keyevent 26'
usleep 15000000
phase "2 asleep (screen off, nothing else changed)"
say "-- Android asleep: wake locks, idle state --"
$A 'dumpsys power | grep -E "mWakefulness=|Wake Locks: size|_WAKE_LOCK"' >> $OUT 2>&1
$A 'dumpsys deviceidle | grep -E "mState=|mLightState="' >> $OUT 2>&1

$A 'svc wifi disable'; usleep 10000000
phase "3 asleep, Wi-Fi off"

echo 0 > /sys/devices/system/cpu/cpu1/online 2>>$OUT
phase "4 asleep, Wi-Fi off, CPU1 offline"

# Android stopped where it stands: what the hardware draws with nothing
# of Android's running.  The outer Linux carries on.
# ONLY WITH STOP_ANDROID=1: on 2026-12-05 Android did not survive it.  Its
# system server restarted in a loop afterwards (the keystore service was
# no longer registered) until `setprop ctl.restart keystore`.  The phase
# measured the same current as the one before it, so there is little
# reason to run it again.
if [ "$STOP_ANDROID" = 1 ]; then
    P=$(android_pids)
    kill -STOP $P 2>/dev/null
    phase "5 asleep, Wi-Fi off, CPU1 offline, Android's processes stopped"
    kill -CONT $P 2>/dev/null
fi

echo 1 > /sys/devices/system/cpu/cpu1/online 2>>$OUT
$A 'svc wifi enable'
usleep 5000000
$A 'dumpsys power | grep -q mWakefulness=Asleep && input keyevent 26'
say "restored at $(cut -d' ' -f1 /proc/uptime) s uptime: cpus $(cat /sys/devices/system/cpu/online), backlight $(cat $BL)"
usleep 30000000
say "30 s later: system server $($A 'pidof system_server'), crashes in the log $($A 'logcat -b crash -d 2>/dev/null | grep -c "FATAL EXCEPTION"')"
rm -f /run/pp-irq0 /run/pp-irq1 /run/pp-t0 /run/pp-t1
