# Inside Android, as root: sh videobench.sh FILE [SECONDS]   (FILE where the player may read it: /sdcard/...)
# On the computer, pipe the output through android/scripts/videobench-report.sh.
# Plays a local clip in AOSP's player and measures one window of it:
# frames the composer showed against the clip's 30 a second (the rest were
# dropped or never decoded), CPU by process, memory, audio underruns, and
# from SurfaceFlinger's frame history how late frames reached the screen
# against the time the player asked for (the player asks by the audio
# clock, so that lateness is the picture's lag behind the sound).
F=$1; N=${2:-20}
ticks() { [ -n "$1" ] && [ -r /proc/$1/stat ] || { echo 0; return; }; set -- $(cat /proc/$1/stat); echo $(( ${14} + ${15} )); }
num() { dumpsys SurfaceFlinger | grep -A3 "^hwcomposer.k93" | grep "$1" | sed "s/.*$2\([0-9]*\).*/\1/"; }
up() { set -- $(cat /proc/uptime); echo ${1%.*}${1#*.}; }
und() { dumpsys media.audio_flinger | grep -A2 "T Name Active" | grep " yes " | tr -s ' ' | sed 's/^ //' | cut -d' ' -f18; }
pss() { dumpsys meminfo $1 2>/dev/null | grep -m1 "TOTAL" | tr -s ' ' | cut -d' ' -f3; }
am force-stop com.android.gallery3d; input keyevent KEYCODE_WAKEUP; logcat -c
am start -n com.android.gallery3d/.app.MovieActivity -a android.intent.action.VIEW -d "file://$F" -t video/mp4 >/dev/null 2>&1
sleep 7
SF=$(pidof surfaceflinger); MC=$(pidof media.codec); AP=$(pidof com.android.gallery3d); ME=$(pidof mediaserver)
L=$(dumpsys SurfaceFlinger --list | grep "^SurfaceView - com.android.gallery3d" | head -1)
dumpsys SurfaceFlinger --latency-clear "$L" >/dev/null 2>&1
a1=$(ticks $SF); b1=$(ticks $MC); c1=$(ticks $AP); d1=$(ticks $ME); v1=$(num "video:" "video: "); i1=$(head -1 /proc/stat); u1=$(und); t1=$(up)
sleep $N
a2=$(ticks $SF); b2=$(ticks $MC); c2=$(ticks $AP); d2=$(ticks $ME); v2=$(num "video:" "video: "); i2=$(head -1 /proc/stat); u2=$(und); t2=$(up)
cs=$(( t2-t1 )); shown=$(( v2-v1 )); want=$(( cs*30/100 ))
echo "$(basename $F): $((cs/100)).$((cs%100)) s; frames shown $shown of $want due = $(( shown*1000/cs )) /10 a second; not shown $(( want > shown ? want-shown : 0 )) ($(( want > shown ? (want-shown)*100/want : 0 ))%)"
echo "  CPU per second of playback, ms: decoder (media.codec) $(( (b2-b1)*1000/cs )), surfaceflinger $(( (a2-a1)*1000/cs )), mediaserver $(( (d2-d1)*1000/cs )), player app $(( (c2-c1)*1000/cs ))"
set -- $i1; x1=$(( $2+$3+$4+$7+$8 )); e1=$5; set -- $i2; x2=$(( $2+$3+$4+$7+$8 )); e2=$5
echo "  both cores busy: $(( (x2-x1)*100 / (x2-x1+e2-e1) ))%; memory: decoder $(pss $MC) kB PSS, mediaserver $(pss $ME) kB, player $(pss $AP) kB, MemAvailable $(grep MemAvailable /proc/meminfo | tr -s ' ' | cut -d' ' -f2) kB"
echo "  audio underrun frames in the window: $(( ${u2:-0} - ${u1:-0} ))"
# (Android has no awk: the frame history goes out raw, one "LAT asked shown ready" line a frame, for videobench-report.sh on the computer)
dumpsys SurfaceFlinger --latency "$L" 2>/dev/null | sed 1d | sed 's/^/LAT /'
dumpsys SurfaceFlinger | grep "32315659 .*SurfaceView" | head -1 | cut -c60-125
logcat -d | grep -o "OMX\.[A-Za-z0-9._]*decoder" | sort | uniq -c | tr '\n' ' '; echo
input keyevent BACK; am force-stop com.android.gallery3d
