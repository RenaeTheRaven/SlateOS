#!/usr/bin/env bash
#
# Drive an Android screen over adb by what is written on it (uiautomator's
# view of the window), for tests that have to go through an application's
# own interface.
#
#   ui.sh texts              every text and content description, with its box
#   ui.sh tap TEXT           tap the middle of the first node whose text or
#                            description is TEXT (exactly); exit 1 if none
#   ui.sh tapre REGEX        the same, a regular expression (grep -E, anchored)
#   ui.sh has TEXT           exit 0 if such a node is on the screen
#   ui.sh wait TEXT [SECS]   until it is (default 30 s)
#
# SERIAL: the device (default the iPad, 10.55.0.2:5555).
set -uo pipefail
SERIAL="${SERIAL:-10.55.0.2:5555}"
A="adb -s $SERIAL"
dump() {
    $A shell 'rm -f /data/local/tmp/ui.xml; uiautomator dump /data/local/tmp/ui.xml >/dev/null 2>&1; cat /data/local/tmp/ui.xml' 2>/dev/null | sed 's/>/>\n/g' |
        sed -n 's/.* text="\([^"]*\)".* content-desc="\([^"]*\)".* bounds="\[\([0-9]*\),\([0-9]*\)\]\[\([0-9]*\),\([0-9]*\)\]".*/\1\t\2\t\3 \4 \5 \6/p' |
        awk -F'\t' '$1 != "" || $2 != "" { t = $1 != "" ? $1 : $2; print t "\t" $3 }'
}
find_box() { # $1 = mode (eq|re), $2 = pattern
    if [ "$1" = eq ]; then dump | awk -F'\t' -v t="$2" '$1 == t { print $2; exit }'
    else dump | grep -E "^($2)	" | head -1 | cut -f2; fi
}
tap_box() { set -- $1; $A shell "input tap $(( ($1 + $3) / 2 )) $(( ($2 + $4) / 2 ))"; }
case "${1:-}" in
    texts) dump ;;
    tap)   b=$(find_box eq "$2"); [ -n "$b" ] || { echo "ui: no \"$2\" on the screen" >&2; exit 1; }; tap_box "$b" ;;
    tapre) b=$(find_box re "$2"); [ -n "$b" ] || { echo "ui: nothing matches \"$2\"" >&2; exit 1; }; tap_box "$b" ;;
    has)   [ -n "$(find_box eq "$2")" ] ;;
    wait)  n=0; until [ -n "$(find_box eq "$2")" ]; do n=$((n + 3)); [ $n -ge "${3:-30}" ] && exit 1; sleep 1; done ;;
    *) sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
