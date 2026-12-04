#!/usr/bin/env bash
# Put Cascadia UI on the running iPad over ssh: into /usr/local/bin of its
# RAM root (gone at the next boot; nothing touches the flash), and set its
# clock from this computer's, as it has no clock of its own.
#
#   ui/scripts/deploy.sh                 copy
#   ui/scripts/deploy.sh --run           copy and start it on the glass
#   ui/scripts/deploy.sh --stop          stop it (console and keyboard back)
#   IPAD=10.55.0.2 KEY=~/.ssh/cascadia   the defaults
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
IPAD="${IPAD:-10.55.0.2}"
KEY="${KEY:-$HOME/.ssh/cascadia}"
KH="$REPO/devices/a5/build/known_hosts"
mkdir -p "$(dirname "$KH")"
SSH=(ssh -i "$KEY" -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$KH" "root@$IPAD")

case "${1:-}" in
    --stop) "${SSH[@]}" /usr/local/bin/cascadia-ui-stop; exit 0 ;;
esac

BIN="$UI/build/cascadia-ui"
[ -x "$BIN" ] || { echo "error: no $BIN -- ui/scripts/build.sh" >&2; exit 1; }
"${SSH[@]}" true || { echo "error: no ssh to root@$IPAD (Linux booted, on the cable?)" >&2; exit 1; }

echo "==> clock: $(date -u '+%Y-%m-%d %H:%M:%S') UTC"
"${SSH[@]}" "date -u -s '$(date -u '+%Y-%m-%d %H:%M:%S')' >/dev/null"

echo "==> copying to /usr/local/bin (RAM)"
# a fresh name and a rename: a running binary cannot be overwritten in place
for f in "$BIN" "$UI/target/cascadia-ui-session" "$UI/target/cascadia-ui-stop"; do
    n=$(basename "$f")
    "${SSH[@]}" "mkdir -p /usr/local/bin && cat > /usr/local/bin/$n.new && chmod 755 /usr/local/bin/$n.new && mv -f /usr/local/bin/$n.new /usr/local/bin/$n" < "$f"
done
# Slate OS's files: the cached wallpaper, the Store's preview catalog and installer
"${SSH[@]}" "mkdir -p /usr/share/slate/store"
put() { "${SSH[@]}" "cat > $2.new && chmod $3 $2.new && mv -f $2.new $2" < "$1"; }
[ -s "$UI/build/gen/wallpaper.bin" ] && put "$UI/build/gen/wallpaper.bin" /usr/share/slate/wallpaper.bin 644
put "$UI/target/store-preview.index" /usr/share/slate/store/preview.index 644
put "$UI/target/slate-pkg" /usr/local/bin/slate-pkg 755
put "$UI/build/slate-verify" /usr/local/bin/slate-verify 755
put "$UI/target/slate-state" /usr/local/bin/slate-state 755
# the administrator and permissions (docs/SECURITY.md)
put "$UI/build/slate-admin" /usr/local/bin/slate-admin 755
# pictures (wallpaper, Photos) and the Wi-Fi transfer page, both run as slate
put "$UI/build/slate-image" /usr/local/bin/slate-image 755
put "$UI/build/slate-transfer" /usr/local/bin/slate-transfer 755
put "$UI/build/slate-splash" /usr/local/bin/slate-splash 755
# AURA: its listener, the speech model, its voice
put "$UI/build/aura-listen" /usr/local/bin/aura-listen 755
[ -x "$UI/build/aura-cloud" ] && put "$UI/build/aura-cloud" /usr/local/bin/aura-cloud 755
"${SSH[@]}" "mkdir -p /usr/share/slate/aura"
put "$UI/target/aura-tools.json" /usr/share/slate/aura/tools.json 644
"${SSH[@]}" "mkdir -p /usr/share/slate/aura/voice"
if ! "${SSH[@]}" "[ -s /usr/share/slate/aura/en-us/mdef ]"; then
    tar -C "$UI/build/third_party/pocketsphinx/pocketsphinx-5.0.4/model/en-us" -cf - en-us cmudict-en-us.dict |
        "${SSH[@]}" "tar -C /usr/share/slate/aura -xf - && chmod -R a+rX /usr/share/slate/aura"
fi
for v in "$UI"/build/gen/aura/*.wav; do [ -s "$v" ] && put "$v" "/usr/share/slate/aura/voice/$(basename "$v")" 644; done
# web apps (docs/WEB.md)
put "$UI/build/slate-runas" /usr/local/bin/slate-runas 755
put "$UI/target/slate-web-session" /usr/local/bin/slate-web-session 755
put "$UI/target/slate-secure" /usr/local/bin/slate-secure 755
put "$UI/target/slate-console-login" /usr/local/bin/slate-console-login 755
# the glass wrapper an older stage 2 wrote into /run: the one today's writes
"${SSH[@]}" "[ -e /run/p105-glass-shell ] && printf '#!/bin/sh\n[ -x /usr/local/bin/slate-console-login ] && exec /usr/local/bin/slate-console-login\nexec /bin/login -f root\n' > /run/p105-glass-shell.new && chmod 755 /run/p105-glass-shell.new && mv -f /run/p105-glass-shell.new /run/p105-glass-shell; true"
# the Store's trusted keys: exactly these (a key removed here is removed there)
"${SSH[@]}" "rm -rf /usr/share/slate/store/keys && mkdir -p /usr/share/slate/store/keys"
for k in "$UI"/target/store-keys/*.pub; do put "$k" "/usr/share/slate/store/keys/$(basename "$k")" 644; done
local_sum=$(sha256sum "$BIN" | cut -d' ' -f1)
remote_sum=$("${SSH[@]}" "sha256sum /usr/local/bin/cascadia-ui" | cut -d' ' -f1)
[ "$local_sum" = "$remote_sum" ] || { echo "error: the copy on the iPad does not match" >&2; exit 1; }
echo "    ok: cascadia-ui $(stat -c %s "$BIN") bytes, sha256 ${local_sum:0:16}"
"${SSH[@]}" "/usr/local/bin/cascadia-ui --probe" | sed 's/^/    /'

if [ "${1:-}" = --run ]; then
    "${SSH[@]}" "/usr/local/bin/cascadia-ui-stop >/dev/null 2>&1; /usr/local/bin/cascadia-ui-session --background"
fi
