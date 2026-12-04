#!/bin/sh
# Turns videobench.sh's raw frame history ("LAT asked shown ready", nanoseconds)
# into one line: how late the picture reached the screen against the time
# the player asked for.  Everything else passes through.
awk '/^LAT / { if ($2 > 0 && $3 > 0 && $2 < 9e18 && $3 < 9e18) { d = ($3 - $2) / 1e6; n++; s += d; if (d > m) m = d; if (d > 40) late++ } next }
     { print }
     END { if (n) printf "  picture against the time asked for (%d frames of history): mean %+.0f ms, worst %+.0f ms, more than 40 ms late: %d\n", n, s / n, m, late + 0
           else print "  no frame timing from SurfaceFlinger for this layer" }'
