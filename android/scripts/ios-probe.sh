#!/usr/bin/env bash
#
# Read-only questions to the iPad's jailbroken iOS (STORAGE_ARCHITECTURE.md,
# section 6): what kind of flash it has and how much room iOS has left.
# Nothing is written to the iPad -- every command below only reads.
#
#   android/scripts/ios-probe.sh         iOS booted, jailbroken (Carbon run), on the cable
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ROOT="$REPO/devices/a5"
OUT="${OUT:-/mnt/development/SlateAndroid/ios-probe.txt}"
fail() { echo "error: $*" >&2; exit 1; }
export BOARD_MODEL=iPad2,1
. "$ROOT/tools/ios-ssh.sh"
ios_setup probe
ios_check_model
{
    echo "# ios-probe $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "## sw_vers / uname"
    ios 'sw_vers 2>/dev/null; uname -a' || true
    echo "## flash-controller0/disk (ioreg, IODeviceTree)"
    ios 'ioreg -p IODeviceTree -n disk -r -w 0 2>/dev/null | grep -E "ppn-device|device-readid|#ce|#block-pages|#page-bytes|#spare-bytes|vendor-type|default-ftl-version|ppn-ftl-ver|meta-per-logical-page|name\"" ' || true
    echo "## storage classes (ioreg)"
    ios 'ioreg -l -w 0 2>/dev/null | grep -E -i "AppleNANDFTL|AppleNANDLegacyFTL|AppleIOPFMI|AppleSwissPPNFTL|YaFTL|PPN|LwVM" | sed "s/^[ |+o-]*//" | cut -c1-160 | sort -u | head -40' || true
    echo "## df"
    ios 'df -h' || true
    echo "## disks"
    ios 'ls -la /dev/disk0* /dev/rdisk0* 2>/dev/null' || true
} | tee "$OUT"
echo "==> written to $OUT"
