# measure whatever is playing now: sh playing.sh SECONDS
N=${1:-10}
ticks() { [ -n "$1" ] && [ -r /proc/$1/stat ] || { echo 0; return; }; set -- $(cat /proc/$1/stat); echo $(( ${14} + ${15} )); }
num() { dumpsys SurfaceFlinger | grep -A3 "^hwcomposer.k93" | grep "$1" | sed "s/.*$2\([0-9]*\).*/\1/"; }
up() { set -- $(cat /proc/uptime); echo ${1%.*}${1#*.}; }      # centiseconds
und() { dumpsys media.audio_flinger | grep -A2 "T Name Active" | grep " yes " | tr -s ' ' | sed 's/^ //' | cut -d' ' -f18; }
SF=$(pidof surfaceflinger); MC=$(pidof media.codec); APP=$(dumpsys window windows | grep mCurrentFocus | sed 's/.* \([a-z0-9.]*\)\/.*/\1/'); AP=$(pidof $APP)
a1=$(ticks $SF); b1=$(ticks $MC); c1=$(ticks $AP); v1=$(num "video:" "video: "); i1=$(head -1 /proc/stat); u1=$(und); t1=$(up)
sleep $N
a2=$(ticks $SF); b2=$(ticks $MC); c2=$(ticks $AP); v2=$(num "video:" "video: "); i2=$(head -1 /proc/stat); u2=$(und); t2=$(up)
cs=$(( t2-t1 ))
echo "app $APP; $((cs/100)).$((cs%100)) s: video frames shown $((v2-v1)) = $(( (v2-v1)*1000/cs )) /10 per second"
echo "CPU per second of playback, ms: surfaceflinger $(( (a2-a1)*1000/cs )), media.codec $(( (b2-b1)*1000/cs )), app $(( (c2-c1)*1000/cs ))"
set -- $i1; x1=$(( $2+$3+$4+$7+$8 )); d1=$5; set -- $i2; x2=$(( $2+$3+$4+$7+$8 )); d2=$5
echo "whole system busy: $(( (x2-x1)*100 / (x2-x1+d2-d1) ))% of 2 cores; MemAvailable $(grep MemAvailable /proc/meminfo | tr -s ' ' | cut -d' ' -f2) kB"
echo "audio track underrun frames in the window: $(( ${u2:-0} - ${u1:-0} )) (track at ${u2:-none})"
dumpsys SurfaceFlinger | grep "32315659 .*SurfaceView" | head -1 | cut -c60-130
