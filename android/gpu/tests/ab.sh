# On the tablet, with the experimental EGL (android/gpu/experimental): the
# frame rate with the copy in eglSwapBuffers (sync=1) and in a thread
# (sync=0), twice each.   sh ab.sh PACKAGE [SECONDS-TO-SETTLE]
# Needs measure.sh beside it, and a tablet doing nothing else.
P=$1; W=${2:-25}; D=$(dirname "$0")
for m in 1 0 1 0; do
    setprop debug.slate.egl.sync $m
    am force-stop $P; sleep 1
    monkey -p $P -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1
    sleep $W
    echo "--- debug.slate.egl.sync=$m"
    sh $D/measure.sh 10 2>/dev/null
done
setprop debug.slate.egl.sync 0
