# Inside Android, as root (on the tablet: slate-android shell 'sh /data/local/tmp/appswitch.sh LABEL [ROUNDS]'):
# a round of application starts and switches, the way a person goes from one
# to the next, and what it cost: wall time, time each start took, pages read
# back from the system image (major faults, file refaults), pages through
# swap, and the seconds some / all tasks stood waiting for memory (PSI).
# Applications are not stopped between rounds: the second round shows what
# coming back to them costs when memory is short.
L=${1:-run}; ROUNDS=${2:-2}
APPS="com.android.settings/.Settings org.schabi.newpipe/.MainActivity de.baumann.browser/.activity.BrowserActivity com.android.calculator2/.Calculator com.android.deskclock/.DeskClock com.android.gallery3d/.app.GalleryActivity"
up() { set -- $(cat /proc/uptime); echo ${1%.*}${1#*.}; }
vm() { grep -E "^$1 " /proc/vmstat | cut -d' ' -f2; }
psi() { grep "^$1" /proc/pressure/memory 2>/dev/null | sed 's/.*total=//'; }
snap() { echo "$(up) $(vm pgmajfault) $(vm workingset_refault_file) $(vm pswpin) $(vm pswpout) $(psi some) $(psi full)"; }
for p in $APPS; do am force-stop ${p%%/*}; done
input keyevent HOME; sleep 5
set -- $(snap); t0=$1; f0=$2; r0=$3; i0=$4; o0=$5; s0=${6:-0}; u0=${7:-0}
r=1
while [ $r -le $ROUNDS ]; do
  for a in $APPS; do
    t1=$(up)
    timeout 90 am start -W -n $a > /data/local/tmp/am.out 2>&1
    t2=$(up)
    echo "$L round $r ${a%%/*}: $(( (t2-t1)*10 )) ms ($(grep -E 'TotalTime|Status|LaunchState' /data/local/tmp/am.out | tr -d '\r' | tr '\n' ' '))"
    sleep 2
  done
  r=$((r+1))
done
input keyevent HOME; sleep 2
set -- $(snap)
echo "$L total: $(( ($1-t0)/100 )) s wall; major faults $(($2-f0)); file refaults $(($3-r0)) pages; swapped in $(($4-i0)), out $(($5-o0)) pages; waiting for memory: some $(( (${6:-0}-s0)/1000 )) ms, all $(( (${7:-0}-u0)/1000 )) ms; MemAvailable $(grep MemAvailable /proc/meminfo | tr -s ' ' | cut -d' ' -f2) kB; crashes $(logcat -d -b crash | grep -c 'FATAL EXCEPTION')"
