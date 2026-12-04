#!/usr/bin/env bash
# AURA's cloud keys onto the running iPad -- and only there (docs/AURA.md).
#
#   ui/scripts/aura-keys.sh push      ~/.config/slate/aura.env -> /etc/slate/aura/secrets
#   ui/scripts/aura-keys.sh remove    gone from the iPad
#   ui/scripts/aura-keys.sh status    which keys the iPad has (names, never values)
#
# The file on the iPad is root:aura 0640: readable by aura-cloud (run as the
# user aura), not by apps (the user slate).  It lives in RAM, is left out
# of slate-state and of every image (./cascadia refuses to build one with
# it), so after a boot it is pushed again.  The keys travel over ssh's
# stdin: never on a command line, in a log, or in this output.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
ENV_FILE="${AURA_ENV:-$HOME/.config/slate/aura.env}"
SSH=(ssh -i "${KEY:-$HOME/.ssh/cascadia}" -o BatchMode=yes -o ConnectTimeout=8 -o UserKnownHostsFile="$REPO/devices/a5/build/known_hosts" "root@${IPAD:-10.55.0.2}")
case "${1:-}" in
push)
    [ -r "$ENV_FILE" ] || { echo "error: no $ENV_FILE" >&2; exit 1; }
    # only the three names AURA uses, values as they are
    grep -E '^[[:space:]]*(export[[:space:]]+)?(GROQ_API_KEY|ELEVENLABS_API_KEY|ELEVENLABS_VOICE_ID)=' "$ENV_FILE" |
        sed -E 's/^[[:space:]]*(export[[:space:]]+)?//' |
        "${SSH[@]}" 'umask 077; mkdir -p /etc/slate/aura && cat > /etc/slate/aura/secrets.new &&
            chown root:aura /etc/slate/aura /etc/slate/aura/secrets.new && chmod 750 /etc/slate/aura &&
            chmod 640 /etc/slate/aura/secrets.new && mv /etc/slate/aura/secrets.new /etc/slate/aura/secrets &&
            echo "pushed: $(cut -d= -f1 /etc/slate/aura/secrets | tr "\n" " ")"'
    ;;
remove) "${SSH[@]}" 'rm -f /etc/slate/aura/secrets && echo removed' ;;
status) "${SSH[@]}" '[ -f /etc/slate/aura/secrets ] && { ls -l /etc/slate/aura/secrets; cut -d= -f1 /etc/slate/aura/secrets; } || echo "no keys"' ;;
*) sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
