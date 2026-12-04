#!/usr/bin/env bash
#
# Wi-Fi stability on the iPad, watched over the cable while Android runs.
#
#   android/scripts/wifi-soak.sh run [MINUTES] [--stress]   one line a minute into
#                                                 $ART/ipad-runs/wifi-soak-<start>.csv
#   android/scripts/wifi-soak.sh report [FILE]    what the newest (or that) run saw
#
# Each line: the time, the tablet's uptime, whether Android calls the network
# connected, the signal, how many of 5 pings to 1.1.1.1 came back through
# wlan0 and their average time, and four counters that must stay where they
# are: kernel oopses, brcmfmac error lines, SDIO host errors, Android fatal
# exceptions.  A tablet that stops answering on the cable is a line too
# ("gone"): that is how a reset to iOS shows.
#
# --stress adds, every 10 minutes, what crashed the driver on 2026-12-03:
# action frames outside a P2P session (the Wi-Fi Direct screen is opened for
# 20 s, which starts a search on the social channels) and, every 30 minutes,
# Wi-Fi off and on again.  It takes the screen away from whoever is using
# the tablet, so it is not the default.
#
# Nothing here prints or stores a network's name, address or key.
set -euo pipefail

ART="${SLATE_ANDROID_ART:-/mnt/development/SlateAndroid}"
RUNS="$ART/ipad-runs"
IP="${SLATE_IPAD:-10.55.0.2}"
SSH=(ssh -i "$HOME/.ssh/cascadia" -o ConnectTimeout=8 -o ServerAliveInterval=10 -o ServerAliveCountMax=2
     -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR "root@$IP")

# one sample, made on the tablet; prints one comma-separated line
SAMPLE='
A=/usr/local/bin/slate-android
up=$(cut -d" " -f1 /proc/uptime | cut -d. -f1)
oops=$(dmesg | grep -c -E "Oops|Unable to handle kernel|BUG:")
brcm=$(dmesg | grep -v "Direct firmware load" | grep -c -E "brcmf.*(error|fail|timeout)|HT Avail")
sdio=$(dmesg | grep -v "Direct firmware load" | grep -c -E "sdhci.*(error|could not|timeout)|mmc[0-9].*error")
$A shell "
  c=\$(dumpsys connectivity 2>/dev/null | grep -c \"type: WIFI.*CONNECTED/CONNECTED\")
  r=\$(dumpsys wifi 2>/dev/null | grep -o \"rssi=-[0-9]*\" | tail -1 | grep -o \"\\-[0-9]*\")
  p=\$(ping -I wlan0 -c 5 -i 0.4 -W 3 1.1.1.1 2>/dev/null | tail -2)
  got=\$(echo \"\$p\" | grep -o \"[0-9]* received\" | grep -o \"[0-9]*\")
  avg=\$(echo \"\$p\" | grep -o \"= [0-9.]*/[0-9.]*\" | cut -d/ -f2)
  f=\$(logcat -d -b crash 2>/dev/null | grep -c \"FATAL EXCEPTION\")
  echo \"\$c,\${r:-},\${got:-0},\${avg:-},\$f\"
" 2>/dev/null | tr -d "\r" | tail -1 | sed "s/^/$up,/; s/\$/,$oops,$brcm,$sdio/"
'

stress_p2p() {
    "${SSH[@]}" "/usr/local/bin/slate-android shell 'am start -a android.settings.WIFI_DIRECT_SETTINGS >/dev/null 2>&1; sleep 20; input keyevent HOME'" >/dev/null 2>&1 || true
}
stress_toggle() {
    "${SSH[@]}" "/usr/local/bin/slate-android shell 'svc wifi disable; sleep 8; svc wifi enable'" >/dev/null 2>&1 || true
}

cmd_run() {
    local minutes=60 stress=0 a
    for a in "$@"; do case "$a" in --stress) stress=1 ;; *) minutes="$a" ;; esac; done
    mkdir -p "$RUNS"
    local out="$RUNS/wifi-soak-$(date +%Y%m%d-%H%M%S).csv" n=0 line
    echo "time,uptime_s,connected,rssi_dbm,pings_of_5,ping_avg_ms,fatal_exceptions,kernel_oops,brcmf_errors,sdio_errors,note" > "$out"
    echo "==> $out ($minutes minutes$([ $stress = 1 ] && echo ', with stress'))"
    while [ $n -lt "$minutes" ]; do
        local t0=$SECONDS note=""
        if [ $stress = 1 ] && [ $n -gt 0 ]; then
            if [ $((n % 30)) = 0 ]; then stress_toggle; note="after wifi off/on"
            elif [ $((n % 10)) = 0 ]; then stress_p2p; note="after wifi-direct search"; fi
        fi
        line=$(timeout 60 "${SSH[@]}" "$SAMPLE" 2>/dev/null || true)
        if [ -n "$line" ]; then echo "$(date +%T),$line,$note" >> "$out"
        else echo "$(date +%T),gone,,,,,,,,,$note" >> "$out"; fi
        n=$((n + 1))
        local rest=$((60 - (SECONDS - t0)))
        [ $rest -gt 0 ] && sleep $rest
    done
    cmd_report "$out"
}

cmd_report() {
    local f="${1:-$(ls -t "$RUNS"/wifi-soak-*.csv 2>/dev/null | head -1)}"
    [ -s "$f" ] || { echo "no run yet" >&2; exit 1; }
    python3 - "$f" <<'PYEOF'
import csv, sys
rows = list(csv.DictReader(open(sys.argv[1])))
gone = [r for r in rows if r['uptime_s'] == 'gone']
ok = [r for r in rows if r['uptime_s'] != 'gone']
print('%s: %d samples, %s .. %s' % (sys.argv[1].split('/')[-1], len(rows), rows[0]['time'] if rows else '-', rows[-1]['time'] if rows else '-'))
print('  tablet not answering on the cable: %d samples' % len(gone))
if ok:
    conn = sum(1 for r in ok if r['connected'] not in ('', '0'))
    pings = sum(int(r['pings_of_5'] or 0) for r in ok)
    avg = [float(r['ping_avg_ms']) for r in ok if r['ping_avg_ms']]
    rssi = [int(r['rssi_dbm']) for r in ok if r['rssi_dbm']]
    print('  connected in %d of %d samples; pings answered %d of %d (%.1f%%)' % (conn, len(ok), pings, 5 * len(ok), 100.0 * pings / (5 * len(ok))))
    if avg: print('  ping average %.0f ms (worst minute %.0f ms)' % (sum(avg) / len(avg), max(avg)))
    if rssi: print('  signal %d .. %d dBm' % (min(rssi), max(rssi)))
    ups = [int(r['uptime_s']) for r in ok]
    restarts = sum(1 for a, b in zip(ups, ups[1:]) if b < a)
    print('  tablet restarts seen: %d;  uptime at the end %d s' % (restarts, ups[-1]))
    for k, label in (('kernel_oops', 'kernel oopses'), ('brcmf_errors', 'brcmfmac error lines'), ('sdio_errors', 'SDIO host errors'), ('fatal_exceptions', 'Android fatal exceptions')):
        v = [int(r[k] or 0) for r in ok]
        print('  %s: %d at the start, %d at the end, highest %d' % (label, v[0], v[-1], max(v)))
    notes = [r for r in ok if r['note']]
    if notes: print('  stress steps: %d' % len(notes))
PYEOF
}

c="${1:-}"; shift || true
case "$c" in
    run) cmd_run "$@" ;;
    report) cmd_report "$@" ;;
    *) sed -n '3,24p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
