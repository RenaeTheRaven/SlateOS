#!/usr/bin/env bash
#
# Install an application from Google Play on the tablet itself, through
# Aurora Store's own interface (an anonymous session, or the account the
# owner logged in with) and Android's installer -- the way a person would,
# with the taps scripted (ui.sh).  Aurora Store must be installed and past
# its first-run screens.
#
#   play-install.sh PACKAGE [MINUTES]     default: 20 minutes
#
# Exit 0: installed (prints the version and who installed it).
# Exit 1: not installed (prints what Aurora or Play said).
# Nothing here goes around Play: a paid application that the session has
# not bought, or one Play does not offer this device, is not installed.
set -uo pipefail
PKG="${1:?a package name}"; MIN="${2:-20}"
SERIAL="${SERIAL:-10.55.0.2:5555}"
A="adb -s $SERIAL"; U="$(dirname "$0")/ui.sh"
have() { $A shell pm list packages 2>/dev/null | tr -d '\r' | grep -qx "package:$PKG"; }
report() { $A shell "dumpsys package $PKG" | grep -E 'versionName|installerPackageName' | tr -d '\r' | tr -s ' ' | tr '\n' ' '; echo; }
have && { echo "already installed:"; report; exit 0; }

$A shell "am force-stop com.aurora.store; am start -a android.intent.action.VIEW -d 'market://details?id=$PKG' com.aurora.store" >/dev/null 2>&1
sleep 8
"$U" tap Open 2>/dev/null          # Aurora's "an external app wants to open" sheet
sleep 12
if ! "$U" has Install; then
    echo "Play's page has no Install button.  It says:"; "$U" texts | cut -f1 | head -12 | tr '\n' '|'; echo
    exit 1
fi
"$U" texts | cut -f1 | sed -n '1,3p' | tr '\n' '|'; echo
"$U" tap Install
end=$(( $(date +%s) + MIN * 60 )); tries=0
while [ "$(date +%s)" -lt "$end" ]; do
    sleep 10
    have && { echo "installed:"; report; exit 0; }
    focus=$($A shell 'dumpsys window windows | grep mCurrentFocus' 2>/dev/null)
    case "$focus" in
        *packageinstaller*) "$U" tapre 'INSTALL|Install' 2>/dev/null ;;      # Android's own question
        *aurora*)
            # Aurora's error sheet (seen: "Failed to verify downloaded files",
            # "Collection is empty."): say what it was, and ask once more --
            # the second time the files are already there
            if "$U" has Okay 2>/dev/null; then
                echo "Aurora: $("$U" texts | cut -f1 | grep -v -E '^(Okay|Copy|Close sheet|Drag handle|App installer)$' | tail -1)"
                "$U" tap Okay; sleep 2
                tries=$((tries + 1)); [ $tries -ge 3 ] && break
                "$U" tap Install 2>/dev/null
            fi ;;
    esac
done
echo "not installed after $MIN minutes (or three refusals)"
exit 1
