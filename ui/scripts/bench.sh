#!/usr/bin/env bash
# Scrolling, measured on the iPad: a Start layout taller than the screen,
# scrolled up and down every 2 s for 20 s (the UI's demo mode), and the
# UI's own metrics lines.  The layout and the session are put back after.
#
#   ui/scripts/bench.sh            [ENV=VALUE ...]   (passed to cascadia-ui)
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
SSH=(ssh -i "${KEY:-$HOME/.ssh/cascadia}" -o BatchMode=yes -o UserKnownHostsFile="$REPO/devices/a5/build/known_hosts" "root@${IPAD:-10.55.0.2}")
envs="$*"
"${SSH[@]}" "
set -e
conf=/etc/cascadia-ui/start.conf
[ -f \$conf ] && cp \$conf /tmp/bench-start.conf.saved
mkdir -p /etc/cascadia-ui
printf 'clock large\nweather large\ncalendar wide\naura large\nmusic wide\nsettings medium\nwifi medium\nfiles medium\nphotos medium\nnotes medium\ncalculator medium\nterminal medium\nstore medium\n' > \$conf
/usr/local/bin/cascadia-ui-stop >/dev/null 2>&1 || true
: > /tmp/cascadia-ui.log
env $envs /usr/local/bin/cascadia-ui-session --background >/dev/null
sleep 6
p=\$(pidof cascadia-ui)
kill -USR2 \$p; sleep 20; kill -USR2 \$p; sleep 1
grep '^metrics' /tmp/cascadia-ui.log | tail -3
grep -E 'VmHWM|Threads' /proc/\$p/status | tr '\n' ' '; echo
rm -f \$conf
[ -f /tmp/bench-start.conf.saved ] && mv /tmp/bench-start.conf.saved \$conf
/usr/local/bin/cascadia-ui-stop >/dev/null 2>&1 || true
/usr/local/bin/cascadia-ui-session --background >/dev/null
"
