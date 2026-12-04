# On the tablet (adb push to /data/local/tmp): what the application in front
# costs, over N seconds.   sh measure.sh [SECONDS]
#   frames composed   hwcomposer.k93's own count (dumpsys SurfaceFlinger)
#   CPU per second    the application's and SurfaceFlinger's, from /proc/PID/stat
#   busy              both cores, from /proc/stat
N=${1:-10}
ticks() { [ -n "$1" ] && [ -r /proc/$1/stat ] || { echo 0; return; }; set -- $(cat /proc/$1/stat); echo $(( ${14} + ${15} )); }
frames() { dumpsys SurfaceFlinger | grep -A1 "^hwcomposer.k93" | grep "frames=" | sed "s/.*frames=\([0-9]*\).*/\1/"; }
up() { set -- $(cat /proc/uptime); echo ${1%.*}${1#*.}; }
SF=$(pidof surfaceflinger); APP=$(dumpsys window windows | grep mCurrentFocus | sed 's/.* \([a-zA-Z0-9._]*\)\/.*/\1/'); AP=$(pidof $APP)
a1=$(ticks $SF); c1=$(ticks $AP); f1=$(frames); i1=$(head -1 /proc/stat); t1=$(up)
sleep $N
a2=$(ticks $SF); c2=$(ticks $AP); f2=$(frames); i2=$(head -1 /proc/stat); t2=$(up)
cs=$(( t2-t1 ))
echo "app $APP (pid $AP) egl $(grep -o "libEGL_[a-z]*" /proc/$AP/maps 2>/dev/null | sort -u | tr '\n' ' '); $((cs/100)).$((cs%100)) s: frames composed $((f2-f1)) = $(( (f2-f1)*1000/cs )) /10 per second"
echo "CPU per second, ms: surfaceflinger $(( (a2-a1)*1000/cs )), app $(( (c2-c1)*1000/cs ))"
set -- $i1; x1=$(( $2+$3+$4+$7+$8 )); d1=$5; set -- $i2; x2=$(( $2+$3+$4+$7+$8 )); d2=$5
echo "whole system busy: $(( (x2-x1)*100 / (x2-x1+d2-d1) ))% of 2 cores; MemAvailable $(grep MemAvailable /proc/meminfo | tr -s ' ' | cut -d' ' -f2) kB; app PSS $(dumpsys meminfo $AP | grep "TOTAL:" | tr -s ' ' | cut -d' ' -f3) kB"
