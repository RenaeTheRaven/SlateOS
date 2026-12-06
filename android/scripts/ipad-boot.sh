#!/usr/bin/env bash
#
# The first boots of the Android edition on the iPad, as one command: it
# checks what it needs, boots the bundle through kDFU, starts Android and
# collects everything worth reading into one directory, so that a boot that
# goes wrong still leaves its evidence on the computer.
#
#   android/scripts/ipad-boot.sh            the whole run
#   android/scripts/ipad-boot.sh collect    only collect from an iPad already in Linux
#   android/scripts/ipad-boot.sh klog       only start following the kernel's log (below)
#
# Before it: the iPad in iOS, unlocked, on the cable, and **jailbroken in
# this boot** -- open Carbon on the iPad and tap Jailbreak (it is
# semi-untethered: every reboot undoes it).  During it: when the iPad's
# screen goes dark, press Home once.
#
# It writes nothing to the iPad's NAND: kDFU loads the kernel into RAM, the
# iOS probe only reads.  Results: /mnt/development/SlateAndroid/ipad-runs/<time>/
set -uo pipefail
# the iPad 2 Wi-Fi among several iOS devices on USB (lib/usbmux.py)
export IOS_USB_PRODUCT="${IOS_USB_PRODUCT:-0x129f}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
A5="$REPO/devices/a5"
STORE="${STORE:-/mnt/development/SlateAndroid/store}"
RUN="/mnt/development/SlateAndroid/ipad-runs/$(date +%Y%m%d-%H%M%S)"
IPAD=10.55.0.2
SSH=(ssh -i "$HOME/.ssh/cascadia" -o BatchMode=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null
     -o LogLevel=ERROR -o ConnectTimeout=5 root@$IPAD)
say() { printf '\n==> %s\n' "$*"; }
linux_up() { "${SSH[@]}" true 2>/dev/null; }

collect() {
    mkdir -p "$RUN"
    say "collecting into $RUN"
    "${SSH[@]}" 'uname -a; cat /proc/cmdline; echo; cat /proc/meminfo; echo; free -m; echo; cat /proc/swaps; echo; mount' > "$RUN/linux.txt" 2>&1
    "${SSH[@]}" dmesg > "$RUN/dmesg.txt" 2>&1
    "${SSH[@]}" 'cat /tmp/slate-android.log /run/slate-android/init.out 2>/dev/null; echo; /usr/local/bin/slate-android status' > "$RUN/slate-android.txt" 2>&1
    "${SSH[@]}" 'cat /proc/bus/input/devices; ls -la /dev/input /dev/graphics /dev/fb0 /dev/snd 2>&1; cat /proc/asound/cards 2>&1; ip addr; ip rule; ip route show table all' > "$RUN/devices.txt" 2>&1
    "${SSH[@]}" '/usr/local/bin/slate-android logcat -d 2>/dev/null' > "$RUN/logcat.txt" 2>&1
    if adb connect $IPAD:5555 2>/dev/null | grep -q connected; then
        adb -s $IPAD:5555 shell getprop > "$RUN/getprop.txt" 2>&1
        adb -s $IPAD:5555 shell dumpsys meminfo > "$RUN/meminfo.txt" 2>&1
        adb -s $IPAD:5555 shell 'cat /proc/meminfo; ps -A -o PID,RSS,NAME | sort -k2 -n -r | head -40' > "$RUN/android-mem.txt" 2>&1
        adb -s $IPAD:5555 exec-out screencap -p > "$RUN/screen.png" 2>/dev/null
        adb -s $IPAD:5555 shell dumpsys SurfaceFlinger > "$RUN/surfaceflinger.txt" 2>&1
        adb -s $IPAD:5555 shell dumpsys input > "$RUN/input.txt" 2>&1
    else
        echo "adb did not connect to $IPAD:5555" > "$RUN/adb.txt"
    fi
    ls -la "$RUN"
}

# The kernel's log, followed from the computer for as long as the tablet
# runs.  The tablet keeps nothing across a reset (2026-12-03: it reset
# under a game and the reason went with it): the last lines before one are
# then in ipad-runs/kernel-follow-<time>.log and nowhere else.
klog_follow() {
    local log="/mnt/development/SlateAndroid/ipad-runs/kernel-follow-$(date +%Y%m%d-%H%M%S).log"
    mkdir -p "$(dirname "$log")"
    pkill -f 'cat /dev/kmsg # slate-klog' 2>/dev/null
    setsid nohup "${SSH[@]}" -o ServerAliveInterval=10 -o ServerAliveCountMax=3 \
        'cat /dev/kmsg # slate-klog' > "$log" 2>&1 </dev/null &
    say "the kernel's log is followed into $log"
}

if [ "${1:-}" = klog ]; then
    linux_up || { echo "error: no ssh to the iPad's Linux at $IPAD" >&2; exit 1; }
    klog_follow; exit 0
fi

if [ "${1:-}" = collect ]; then
    linux_up || { echo "error: no ssh to the iPad's Linux at $IPAD" >&2; exit 1; }
    collect; exit 0
fi

say "the store"
for f in system.sfs ramdisk.img data.img; do
    [ -s "$STORE/$f" ] || { echo "error: no $STORE/$f -- android/scripts/store.sh images / data" >&2; exit 1; }
done
"$REPO/android/scripts/store.sh" up || exit 1
[ -s "$A5/output/staging-bundle.bin" ] || { echo "error: no bundle -- CASCADIA_EDITION=android ./cascadia k93 build" >&2; exit 1; }

if linux_up; then
    say "the iPad is already in Linux -- not booting it again"
else
    say "read-only questions to iOS (flash kind, free space)"
    if ! "$REPO/android/scripts/ios-probe.sh"; then
        cat >&2 <<'MSG'

The iPad's iOS did not answer ssh.  On the iPad:
  1. unlock it, open Carbon, tap Jailbreak, wait for it to finish (the
     screen flickers, the lock screen returns);
  2. leave it unlocked on the cable, and run this command again.
MSG
        exit 2
    fi
    say "booting the Android edition (kDFU).  WHEN THE IPAD'S SCREEN GOES DARK, PRESS HOME ONCE."
    ( cd "$REPO" && CASCADIA_EDITION=android ./cascadia k93 flash --kdfu --no-link --no-uart ) || {
        echo "error: the boot command failed (above)" >&2; exit 1; }
    say "waiting for the iPad's Linux (up to 4 minutes)"
    n=0; until linux_up; do n=$((n+1)); [ $n -gt 48 ] && { echo "error: no ssh at $IPAD after 4 minutes.  If the screen is still dark, press Home." >&2; exit 1; }; sleep 5; done
fi

say "the iPad's Linux is up"
"${SSH[@]}" 'uname -r; grep -o "slate.edition=[a-z]*" /proc/cmdline; ls -la /dev/binder /dev/ashmem'
"${SSH[@]}" 'grep -qw slate.edition=android /proc/cmdline' || { echo "error: this is not the Android edition's kernel" >&2; exit 1; }
klog_follow

# stage 2 starts Android by itself; only start it here if it is neither up nor on its way
if ! "${SSH[@]}" '/usr/local/bin/slate-android status' 2>/dev/null | grep -qE 'Android: (running|starting)'; then
    say "starting Android"
    "${SSH[@]}" '/usr/local/bin/slate-android start' || { collect; exit 1; }
fi

say "waiting for Android to finish booting (first boot: up to 25 minutes on this CPU)"
n=0; booted=0
while [ $n -lt 150 ]; do
    # over ssh, not adb: adbd has been seen to stop answering for good when
    # a client connects and gives up repeatedly while Android is still booting
    if [ "$("${SSH[@]}" '/usr/local/bin/slate-android shell getprop sys.boot_completed' 2>/dev/null | tr -d '\r')" = 1 ]; then booted=1; break; fi
    n=$((n+1)); sleep 10
    [ $((n % 6)) = 0 ] && printf '    %d min: %s\n' $((n/6)) "$("${SSH[@]}" '/usr/local/bin/slate-android status' 2>/dev/null | head -n 1)"
done
# A development session: an oops in a driver kills the task it happened in
# and is logged, instead of being a panic -- which here is a reboot into
# iOS ten seconds later with the reason gone (Android's init.rc asks for
# the panic; the image keeps that default, this is only for sessions
# started by this script).  The follower above then has the oops.
"${SSH[@]}" 'echo 0 > /proc/sys/kernel/panic_on_oops; echo "kernel.panic_on_oops=$(cat /proc/sys/kernel/panic_on_oops) for this session"'
[ $booted = 1 ] && say "ANDROID BOOTED (sys.boot_completed=1).  Look at the iPad: is the launcher on the screen, and does touch work?" \
                || say "Android did not report boot_completed in 25 minutes"
collect
