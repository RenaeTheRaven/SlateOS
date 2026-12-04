#!/bin/sh
# EXPERIMENTAL -- not part of the Alpha build, not in the bundle.
#
# Which video decoder core does the A5 carry?  Powers the decoder block
# (Apple's device tree: arm-io/vxd, clock gates VDEC under HPERF-NRT) the
# way the port's kernel powers any block, reads the identification
# registers this family of Imagination decoders has, and powers it off
# again.  No firmware is loaded, nothing is written to the block itself.
#
# Run on the tablet's Linux (the outer one), with Android stopped:
#   sh vxd-identify.sh state    the gates and the clock, as they are (reads of the power manager only)
#   sh vxd-identify.sh on       switch HPERF-NRT and VDEC on; gives up and undoes it if a gate does not settle
#   sh vxd-identify.sh id       read the block (only after `on` succeeded)
#   sh vxd-identify.sh off      switch both off again
#   sh vxd-identify.sh all      state, on, id, off
#
# Addresses: the power manager is 0x3f100000; the gates' registers come from
# the device tree's own table (devices/a5/scripts/adt-pmgr-map.py):
# HPERF-NRT 0x3f10102c (its clock: 0x3f100078), VDEC 0x3f101030.  The block
# is arm-io + 0x08100000 = 0x38100000, 1 MiB.  Register offsets are those of
# Imagination's MSVDX as Intel published them (psb_video, src/hwdefs,
# MIT-style licence): system block at 0x600, CORE_ID +0x30, CORE_REV +0x40.
#
# If the tablet hangs: Power + Home for 10 s; iOS starts; nothing is lost.
NRT=3f10102c; VDEC=3f101030; NRTCLK=3f100078; VXD=38100000
rd() { peek r $1 1 | sed 's/^[0-9a-f]*: *//'; }
hex() { printf '%08x' "$1"; }
state() {
    echo "HPERF-NRT gate  $NRT = $(rd $NRT)    (bits 7:4 = state now, 3:0 = state asked for; f = on)"
    echo "VDEC gate       $VDEC = $(rd $VDEC)"
    echo "HPERF-NRT clock $NRTCLK = $(rd $NRTCLK)"
}
gate_on() {     # NAME REG
    v=$((0x$(rd $2)))
    case "$(rd $2)" in --------) echo "$1: its register cannot be read"; return 1 ;; esac
    peek w $2 $(hex $(( (v & ~0x10f) | 0xf ))) >/dev/null
    n=0
    while [ $n -lt 50 ]; do
        v=$((0x$(rd $2)))
        [ $(( (v >> 4) & 15 )) = 15 ] && { echo "$1: on ($(hex $v)) after $n looks"; return 0; }
        n=$((n + 1)); usleep 2000
    done
    echo "$1: did NOT settle ($(hex $v)): switching it off again"
    gate_off "$1" $2
    return 1
}
gate_off() {
    v=$((0x$(rd $2)))
    peek w $2 $(hex $(( (v | 0x300) & ~0xf ))) >/dev/null
    n=0
    while [ $n -lt 50 ]; do
        v=$((0x$(rd $2)))
        [ $(( (v >> 4) & 15 )) = 0 ] && { echo "$1: off ($(hex $v))"; return 0; }
        n=$((n + 1)); usleep 2000
    done
    echo "$1: did not go off ($(hex $v))"; return 1
}
id() {
    v=$((0x$(rd $VDEC)))
    [ $(( (v >> 4) & 15 )) = 15 ] || { echo "VDEC is not on: sh $0 on"; return 1; }
    echo "the block's system registers, 0x38100600..0x3810067c (CORE_ID is the word at ...630, CORE_REV at ...640):"
    peek r 38100600 32
    cid=$(rd 38100630); rev=$(rd 38100640)
    echo "CORE_ID  = $cid   (group id = bits 31:24, core id = 23:16, configuration = 15:0)"
    echo "CORE_REV = $rev   (designer = 31:24, major = 23:16, minor = 15:8, maintenance = 7:0)"
    echo "the same two words read again: $(rd 38100630) $(rd 38100640)   (a dead block returns changing rubbish)"
    echo "MTX (the block's own processor) registers 0x38100000..0x1c:"
    peek r 38100000 8
    echo "what an unpowered neighbour reads as, for comparison (0x38000630, the encoder's window):"
    peek r 38000630 1
}
case "${1:-}" in
    state) state ;;
    on) gate_on HPERF-NRT $NRT && gate_on VDEC $VDEC ;;
    id) id ;;
    off) gate_off VDEC $VDEC; gate_off HPERF-NRT $NRT ;;
    all) echo "== as it is"; state
         echo "== before power: the ID words read as $(rd 38100630) $(rd 38100640)"
         echo "== on"; gate_on HPERF-NRT $NRT && gate_on VDEC $VDEC || exit 1
         state; echo "== identification"; id
         echo "== off"; gate_off VDEC $VDEC; gate_off HPERF-NRT $NRT; state ;;
    *) sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
