#!/usr/bin/env bash
# Web apps with the cable out (docs/WEB.md): a test the iPad runs by itself.
#
#   ui/scripts/web-standalone-test.sh start   over the cable: hand the iPad the test; it
#                                             waits (15 min at most) for the cable to go
#   (pull the cable; the iPad runs it: about 6 minutes)
#   ui/scripts/web-standalone-test.sh fetch   cable back in: the log and screenshots,
#                                             into ui/build/shots/standalone-*/
#
# On the iPad, once usb0 has no carrier: the routes and resolvers, DNS, that
# nothing is mounted over the network, then YouTube (a video, played) and
# YouTube Kids opened from Slate OS as a tap would open them, with memory and
# playback sampled, screenshots, and Home back to Start.  Everything stays in
# the iPad's RAM (/var/lib/slate-web/test).  Nothing is written to its flash.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
SSH=(ssh -i "${KEY:-$HOME/.ssh/cascadia}" -o BatchMode=yes -o ConnectTimeout=8 -o UserKnownHostsFile="$REPO/devices/a5/build/known_hosts" "root@${IPAD:-10.55.0.2}")
VIDEO=${VIDEO:-https://m.youtube.com/watch?v=aqz-KE-bpKQ}

case "${1:-}" in
start)
    "${SSH[@]}" 'mkdir -p /var/lib/slate-web/test && rm -f /var/lib/slate-web/test/*'
    "${SSH[@]}" "cat > /var/lib/slate-web/test/run.sh" <<EOF
#!/bin/sh
D=/var/lib/slate-web/test
L=\$D/log.txt
CTL=/run/cascadia-ui.ctl
say() { echo "\$(date +%T) \$*" >> \$L; }
carrier() { cat /sys/class/net/usb0/carrier 2>/dev/null || echo 0; }
mem() { awk '/MemAvailable|MemFree/{printf "%s %d MB  ", \$1, \$2/1024}' /proc/meminfo; }
rss() { for p in WebKitWebProcess WebKitNetworkProcess slate-web Xorg cascadia-ui; do
          for i in \$(pidof \$p); do printf '%s %s MB  ' \$p \$(awk '/VmRSS/{print int(\$2/1024)}' /proc/\$i/status); done; done; }
shot() { cat /dev/fb0 > \$D/fb-\$1.raw; say "screenshot \$1"; }
say "waiting for the cable to be pulled"
n=0; while [ "\$(carrier)" = 1 ] && [ \$n -lt 900 ]; do sleep 1; n=\$((n+1)); done
[ "\$(carrier)" = 1 ] && { say "cable never pulled: nothing done"; exit 0; }
say "cable out (usb0 carrier \$(carrier)), after \${n} s"
sleep 5
say "routes: \$(ip route | tr '\n' ';')"
say "resolvers: \$(grep nameserver /etc/resolv.conf | tr '\n' ' ')"
say "via: \$(ip route get 1.1.1.1 2>&1 | head -n 1)"
for h in www.youtube.com m.youtube.com www.youtubekids.com rr1---sn-ntq7yned.googlevideo.com i.ytimg.com; do
    say "dns \$h: \$(nslookup \$h 2>&1 | awk '/^Address/ && !/#53/ {print \$NF}' | head -n 2 | tr '\n' ' ')"
done
say "network mounts: \$(awk '\$3 ~ /nfs|cifs|9p/' /proc/mounts | wc -l)"
say "runtime: \$(/usr/local/bin/slate-web-runtime status 2>&1)"
say "before: \$(mem)"
wc -l < /tmp/cascadia-ui.log > \$D/logstart
echo "url=$VIDEO" > /run/slate-web.test
say "launch youtube"
echo "launch youtube" > \$CTL
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18; do
    sleep 10; say "youtube +\$((i*10))s: \$(mem)| \$(rss)"
    [ \$i = 9 ] && shot youtube-90s
done
shot youtube-180s
echo "home single" > \$CTL; sleep 6
say "after Home: \$(pidof slate-web WebKitWebProcess Xorg | wc -w) web processes left; \$(mem)"
rm -f /run/slate-web.test
say "launch youtube-kids"
echo "launch youtube-kids" > \$CTL
for i in 1 2 3 4 5 6 7 8 9; do sleep 10; say "kids +\$((i*10))s: \$(mem)| \$(rss)"; done
shot kids-90s
echo "home single" > \$CTL; sleep 6
say "after Home: \$(pidof slate-web WebKitWebProcess Xorg | wc -w) web processes left; \$(mem)"
shot start
tail -n +\$(( \$(cat \$D/logstart) + 1 )) /tmp/cascadia-ui.log | grep -E 'slate-web|apps:' > \$D/ui-log.txt
say "done; still no cable: \$([ "\$(carrier)" = 1 ] && echo no || echo yes)"
EOF
    "${SSH[@]}" 'chmod 700 /var/lib/slate-web/test/run.sh && setsid /var/lib/slate-web/test/run.sh </dev/null >/dev/null 2>&1 &'
    echo "started: pull the cable now (the iPad waits 15 min); 'fetch' after it is back in"
    ;;
fetch)
    OUT="$UI/build/shots/standalone-$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$OUT"
    "${SSH[@]}" 'cat /var/lib/slate-web/test/log.txt' > "$OUT/log.txt"
    "${SSH[@]}" 'cat /var/lib/slate-web/test/ui-log.txt 2>/dev/null' > "$OUT/ui-log.txt" || true
    geo=$("${SSH[@]}" 'cd /sys/class/graphics/fb0 && echo $(cat virtual_size | tr , " ") $(cat stride) $(cat bits_per_pixel)')
    for f in $("${SSH[@]}" 'cd /var/lib/slate-web/test && ls fb-*.raw 2>/dev/null'); do
        "${SSH[@]}" "cat /var/lib/slate-web/test/$f" > "$OUT/$f"
        # shellcheck disable=SC2086
        python3 -I "$UI/scripts/fb2png.py" "$OUT/$f" "$OUT/${f%.raw}.png" $geo && rm -f "$OUT/$f"
    done
    cat "$OUT/log.txt"; ls "$OUT"
    ;;
*) sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
