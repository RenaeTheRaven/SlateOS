# Storage tests: simulated disks, synthetic data

Nothing here touches the iPad.  The question these tools answer is about
the layers that are ours whatever ends up carrying the bytes: does the
file system holding Android's `/data` come back correct after the power
goes at any moment, and does the launcher cope when it does not?

| | |
|---|---|
| `../qemu/run.sh` with `DATALOG=1` | the emulator's data disk with every write and flush logged (QEMU's `blklogwrites`) |
| `cutlog.py` | rebuilds the disk as a power cut at any log position would have left it, repairs it as the tablet would (`e2fsck -p`), and checks it against what the workload had been promised |
| `guest-workload.sh` | the synthetic workload, run in the emulator's Linux: files written, replaced and deleted, each step made durable before a manifest says so |
| `cut-test.sh synth NAME "MOUNT OPTIONS" [nosync] [CUTS]` | one experiment from a fresh image to a result file |
| `range-test.sh NAME EXTENTS.json [SCALE] [CUTS] [early-clean]` | the same workload with the file system inside listed ranges of a larger volume and a clean/dirty session marker (`dmrange.c` maps the ranges in the emulator, `guest-range.sh` runs the two sessions, `cutlog.py check --ranges` adds the checks); `early-clean` is the control |
| `fsck-test.sh IMAGE NAME` | the launcher's repair-before-mount on an image a simulated cut produced |

Two models of a cut: *ordered* (every write sent is on the disk) and
*volatile* (only what a completed flush covers is certain; any later write
may be missing).  A device that acknowledges a flush it has not carried
out is outside both: see the `nobarrier` control below for what that does.

Results are in STORAGE_ARCHITECTURE.md section 11 and under
`/mnt/development/SlateAndroid/storage-test/` (not in git).
