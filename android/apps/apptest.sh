#!/usr/bin/env bash
#
# One application through the same steps every time, on whatever Android
# `adb -s $SERIAL` reaches (the emulator: 127.0.0.1:5556; the iPad:
# 10.55.0.2:5555), and one line of facts about it in a TSV.
#
#   apptest.sh APK [SECONDS]        install, launch, watch for SECONDS (default 45)
#   LABEL="Its name" apptest.sh PACKAGE [SECONDS]
#                                   one that is installed already (from Google
#                                   Play, on the tablet): launch and watch
#
# What it records, and what each word means:
#   install    pm's own answer (Success, or its INSTALL_FAILED_... reason)
#   launch     "started" if `am start` resolved a launcher activity
#   alive      the process still exists SECONDS later
#   crashes    FATAL EXCEPTION / native crash lines naming the package in logcat
#   focus      whose window has focus at the end (the app's own, if it is drawing)
#   pss_kb     the process's total PSS (dumpsys meminfo)
#   shot       a screenshot, for a human to judge "usable" -- this script never does
#
# Environment: SERIAL, OUT (directory for results; default
# /mnt/development/SlateAndroid/apptest), TARGET (a label for the TSV:
# "emulator" or "ipad").
set -uo pipefail
APK="${1:?an APK}"; SECS="${2:-45}"
SERIAL="${SERIAL:-127.0.0.1:5556}"
OUT="${OUT:-/mnt/development/SlateAndroid/apptest}"
TARGET="${TARGET:-emulator}"
AAPT="${AAPT:-/mnt/development/SlateAndroid/aosp/out/host/linux-x86/bin/aapt}"
A="adb -s $SERIAL"
mkdir -p "$OUT/shots" "$OUT/logs"
adb connect "$SERIAL" >/dev/null 2>&1

installed=
if [ ! -f "$APK" ]; then
    # a package name: what the tablet has installed
    $A shell pm list packages 2>/dev/null | tr -d '\r' | grep -qx "package:$APK" || { echo "error: $APK is neither a file nor installed" >&2; exit 1; }
    installed=$($A shell dumpsys package "$APK" | tr -d '\r')
    badging="package: name='$APK' versionCode='' versionName='$(sed -n 's/^ *versionName=//p' <<<"$installed" | head -n 1)'
application-label:'${LABEL:-$APK}'"
else
badging=$("$AAPT" dump badging "$APK" 2>/dev/null)
fi
pkg=$(sed -n "s/^package: name='\([^']*\)'.*/\1/p" <<<"$badging")
ver=$(sed -n "s/^package: .* versionName='\([^']*\)'.*/\1/p" <<<"$badging")
label=$(sed -n "s/^application-label:'\(.*\)'$/\1/p" <<<"$badging" | head -n 1)
gles=$(sed -n "s/^uses-gl-es: *'\(.*\)'$/\1/p" <<<"$badging" | head -n 1)
[ -n "$pkg" ] || { echo "error: aapt could not read $APK" >&2; exit 1; }

$A logcat -c 2>/dev/null
t0=$(date +%s)
if [ -n "$installed" ]; then install=Success
else
install=$($A install -r "$APK" 2>&1 | tr -d '\r' | grep -E "Success|Failure|INSTALL_|error" | tail -n 1)
fi
t_install=$(( $(date +%s) - t0 ))
launch=-; alive=-; crashes=-; focus=-; pss=-; shot=-
if grep -q Success <<<"$install"; then
    $A shell input keyevent KEYCODE_HOME >/dev/null 2>&1
    act=$($A shell cmd package resolve-activity --brief -c android.intent.category.LAUNCHER "$pkg" 2>/dev/null | tr -d '\r' | tail -n 1)
    if [[ "$act" == */* ]]; then
        $A shell am start -W -n "$act" >"$OUT/logs/$pkg.start.txt" 2>&1 && launch=started || launch=failed
        launch_ms=$(sed -n 's/^TotalTime: *//p' "$OUT/logs/$pkg.start.txt" | tr -d '\r')
        [ -n "$launch_ms" ] && launch="started(${launch_ms}ms)"
        sleep "$SECS"
        $A shell pidof "$pkg" 2>/dev/null | tr -d '\r' | grep -q '[0-9]' && alive=yes || alive=no
        focus=$($A shell dumpsys window windows 2>/dev/null | tr -d '\r' | sed -n 's/.*mCurrentFocus=Window{[^ ]* [^ ]* \([^}]*\)}.*/\1/p' | head -n 1)
        pss=$($A shell dumpsys meminfo "$pkg" 2>/dev/null | tr -d '\r' | awk '$1=="TOTAL"{print $2; exit}')
        shot="$OUT/shots/$TARGET-$pkg.png"
        if [ "$TARGET" = ipad ]; then
            # the panel itself: screencap renders the screen again with GL,
            # 10 s on the iPad with the screen standing still
            "$(dirname "${BASH_SOURCE[0]}")/../scripts/ipad-fbshot.sh" "$shot" >/dev/null 2>&1 || shot=-
        else
            $A exec-out screencap -p > "$shot" 2>/dev/null || shot=-
        fi
    else
        launch="no launcher activity"
    fi
    $A logcat -d -v threadtime > "$OUT/logs/$TARGET-$pkg.logcat.txt" 2>/dev/null
    crashes=$(grep -c -E "FATAL EXCEPTION|Fatal signal|>>> $pkg <<<" "$OUT/logs/$TARGET-$pkg.logcat.txt" 2>/dev/null)
    $A shell am force-stop "$pkg" >/dev/null 2>&1
    $A shell input keyevent KEYCODE_HOME >/dev/null 2>&1
fi
[ -f "$OUT/results.tsv" ] || printf 'date\ttarget\tpackage\tlabel\tversion\tgles\tinstall\tinstall_s\tlaunch\talive\tcrashes\tfocus\tpss_kb\tshot\n' > "$OUT/results.tsv"
printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$(date +%F)" "$TARGET" "$pkg" "$label" "$ver" "${gles:--}" \
    "${install:-no answer}" "$t_install" "$launch" "$alive" "$crashes" "${focus:--}" "${pss:--}" "$shot" | tee -a "$OUT/results.tsv"
