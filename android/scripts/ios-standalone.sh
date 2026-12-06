#!/usr/bin/env bash
#
# The iOS half of the standalone installation (STANDALONE_INSTALL_PROPOSAL.md,
# stages 1 and 2c-ro).  Everything here is done by iOS itself, to its own
# System partition, over ssh: ordinary files, written by iOS's own filesystem
# and flash layer.  No partition table, no boot loader, no NVRAM, no raw
# flash access.  Linux later only READS what was put there.
#
# The iPad: booted into iOS, jailbroken (Carbon run), unlocked, on the cable.
#
#   ios-standalone.sh probe            read-only: versions, room, tools, the
#                                      keyboards in use, the dictionaries
#   ios-standalone.sh loader-test      does kloader start the patched iBEC on
#                                      this iOS?  Nothing on System: the two
#                                      files go to /var/tmp.  The iPad should
#                                      come up in Recovery; it is then sent
#                                      back to iOS (which needs Carbon again)
#   ios-standalone.sh dict-plan        which dictionaries would go, and the room
#   ios-standalone.sh dict-backup      copy ALL of LinguisticData to the
#                                      computer and check the copy
#   ios-standalone.sh dict-rehearse    remove ONE small dictionary, put it
#                                      back from the backup, compare
#   ios-standalone.sh dict-remove      remove the planned ones (after backup)
#   ios-standalone.sh dict-restore     put everything back from the backup
#   ios-standalone.sh boot-install     the start-from-iOS files (the port's
#                                      tools/k93-pcless.sh install)
#   ios-standalone.sh kernel-install [FILE]
#                                      /kernelcache alone, when only the
#                                      kernel changed: the one it replaces is
#                                      kept on the computer and on the iPad
#   ios-standalone.sh kernel-restore [NAME]
#                                      put a kept kernel back from the iPad's
#                                      own copy (no NAME: list them)
#   ios-standalone.sh store-install    Android's system image, ramdisk, GPU
#                                      data and data seed into /slate
#   ios-standalone.sh seed-install     the data seed alone, into /slate
#   ios-standalone.sh ramdisk-install  Android's ramdisk alone, into /slate
#   ios-standalone.sh status           what of all this is on the iPad
#   ios-standalone.sh store-remove     take /slate off again
#   ios-standalone.sh boot-remove      take the start-from-iOS files off again
#   ios-standalone.sh start            run `linux` on iOS now (the cable may
#                                      stay; the screen goes dark: press Home)
#   ios-standalone.sh handover-install the launch daemon that hands over to
#                                      Slate OS when the jailbreak has run
#                                      (android/ios; the owner's word first)
#   ios-standalone.sh handover-remove  take it off again
#   ios-standalone.sh stay | go        keep iOS at the next jailbreak | hand over again
#   ios-standalone.sh launcher-install the Slate OS icon and its root helper
#                                      (android/ios/launcher; the owner's word
#                                      first): one start for one tap
#   ios-standalone.sh launcher-test    the helper under launchd, without
#                                      handing over: switched off, and withdrawn
#   ios-standalone.sh launcher-remove  take all of it off again
#   ios-standalone.sh launcher2-install | launcher2-test | launcher2-remove
#                                      the native launcher (android/ios/
#                                      native-launcher), beside the first one;
#                                      the test runs its helper as a dry run
#   ios-standalone.sh launcher2-snaps DIR
#                                      ask the app for pictures of its own
#                                      screen and fetch them (debugging)
#   ios-standalone.sh handover-test    the daemon's three guards, under launchd, without handing over
#   ios-standalone.sh handover-fire    load the daemon as the jailbreak does: it hands over
#   ios-standalone.sh handover-log     the daemon's log on the iPad
#   ios-standalone.sh hold [SECONDS]   wait for the next jailbreak and set `stay`
#                                      inside the daemon's 25 s of patience
#   ios-standalone.sh handover-watch [SECONDS]
#                                      watch the cable only (nothing is sent to
#                                      iOS): say when iOS is there and when the
#                                      tablet leaves USB under the loader, which
#                                      is the moment to press Home
#   ios-standalone.sh linux-wait [SECONDS]
#                                      then: say when Slate OS answers on the
#                                      cable and when Android has booted
#
# Every step that changes the iPad says what it will do first, and appends
# what it did to $LOG (on the computer) and to /slate/CHANGES.txt (on the iPad).
set -euo pipefail
# the iPad 2 Wi-Fi among several iOS devices on USB (lib/usbmux.py)
export IOS_USB_PRODUCT="${IOS_USB_PRODUCT:-0x129f}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ROOT="$REPO/devices/a5"
ART="${ART:-/mnt/development/SlateAndroid}"
PACK="${PACK:-$ART/store/standalone}"            # android/scripts/standalone.sh pack
BK="${BK:-$ART/ios-backup}"                      # what was taken off iOS
LOG="${LOG:-$ART/ios-standalone.log}"
LD=/System/Library/LinguisticData
SLATE=/slate
# left free on System after a store-install.  50 MiB was the first
# installation's rule; since the data seed went in there are 11 MiB, and a
# replacement of the same size needs MARGIN_KB=8192 (the seed's own margin)
MARGIN_KB="${MARGIN_KB:-$((50 * 1024))}"
export BOARD_MODEL=iPad2,1

say()  { printf '==> %s\n' "$*"; }
note() { printf '    %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }
record() { printf '%s  %s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$*" >> "$LOG"; }
# on the iPad too, once /slate exists
record_ios() { record "$*"; ios "[ -d $SLATE ] && echo '$(date -u +%Y-%m-%dT%H:%M:%SZ)  $*' >> $SLATE/CHANGES.txt; true"; }

connect() {
    . "$ROOT/tools/ios-ssh.sh"
    ios_setup standalone
    ios_check_model
    local v; v=$(ios 'sw_vers -productVersion 2>/dev/null || true')
    note "iOS ${v:-?}"
}

free_kb() { ios 'df -k /' | awk 'NR == 2 { print $4 }'; }
# This iOS has no du, wc, tr, awk, tail or nohup: iOS lists, the computer counts.
# "KB NAME" for every entry of DIR (files rounded up to System's 8 KiB blocks)
ios_du() {
    ios "ls -lR '$1' 2>/dev/null" | python3 -I -c '
import sys
top = sys.argv[1].rstrip("/"); cur = top; kb = {}
for l in sys.stdin:
    l = l.rstrip("\n")
    if l.endswith(":") and l.startswith(top):
        cur = l[:-1]; continue
    f = l.split(None, 8)
    if len(f) < 9 or not l.startswith("-"):
        continue
    rel = (cur + "/" + f[8])[len(top) + 1:]
    name = rel.split("/")[0]
    kb[name] = kb.get(name, 0) + (int(f[4]) + 8191) // 8192 * 8
for n in sorted(kb):
    print(kb[n], n)' "$1"
}
system_rw() {
    if ios 'mount | grep " on / " | grep -q read-only'; then
        note "System is read-only: remounting it read-write"
        ios 'mount -uw /'
    fi
}
# the journal: neither iBEC nor Linux replays it, so let iOS write it out
settle() { say "syncing (sync, 40 s, sync)"; ios 'sync; sleep 40; sync'; }

# send FILE to PATH on iOS, then read it back and compare here: this iOS may
# have no hashing tool at all
put() {    # LOCAL REMOTE
    local want got
    want=$(sha256sum "$1" | cut -d' ' -f1)
    ios "cat > '$2.new'" < "$1"
    got=$(ios "cat '$2.new'" | sha256sum | cut -d' ' -f1)
    [ "$got" = "$want" ] || { ios "rm -f '${2:?}.new'"; fail "$2 arrived damaged ($got, not $want): removed, nothing replaced"; }
    ios "mv '$2.new' '$2'"
    note "ok: $2 ($(stat -c%s "$1") bytes, sha256 ${want:0:16}...)"
}

# ----------------------------------------------------------------- probe ---
cmd_probe() {
    connect
    local out="$ART/ios-probe-standalone.txt"
    {
        echo "# ios-standalone probe $(date -u +%Y-%m-%dT%H:%M:%SZ)"
        echo "## system"; ios 'sw_vers 2>/dev/null; uname -a' || true
        echo "## df"; ios 'df -k / /private/var' || true
        echo "## mount"; ios 'mount' || true
        echo "## tools"
        ios 'for t in tar gzip openssl sha1sum md5 plutil defaults launchctl uicache dpkg apt-get awk wc cut head sed grep du find nohup killall sbreload ldid; do p=$(which $t 2>/dev/null) && echo "$t: $p" || echo "$t: -"; done' || true
        echo "## jailbreak markers"; ios 'ls -la /.installed_* /.cydia_no_stash /var/root/iocaste /usr/bin/iocaste /everuntether 2>/dev/null; true' || true
        echo "## /Library/LaunchDaemons"; ios 'ls /Library/LaunchDaemons 2>/dev/null; true' || true
        echo "## /etc/rc.d"; ios 'ls /etc/rc.d 2>/dev/null; true' || true
        echo "## /Applications (third party and terminals)"; ios 'ls /Applications | grep -i -E "term|cydia|sileo|zebra|melder|filza|ifile|carbon" ; true' || true
        echo "## ours"; ios "ls -la /kernelcache /ramdisk /devicetree /usr/bin/linux /usr/local/cascadia $SLATE 2>/dev/null; true" || true
        echo "## LinguisticData"; ios "ls $LD" | tr '\n' ' ' || true
        echo
        echo "## languages and keyboards in use (from .GlobalPreferences.plist)"
        ios 'cat /var/mobile/Library/Preferences/.GlobalPreferences.plist' 2>/dev/null \
            | python3 -I -c '
import plistlib, sys
try:
    d = plistlib.loads(sys.stdin.buffer.read())
except Exception as e:
    print("unreadable:", e); sys.exit(0)
for k in ("AppleLanguages", "AppleLocale", "AppleKeyboards"):
    print(k, "=", d.get(k))' || true
    } | tee "$out"
    say "written to $out"
}

# the languages iOS is set to use: their dictionaries stay.  KEEP_EXTRA="zh
# zh-hans zh-hant ko tr" keeps more: those four compress the most on disk, and
# without them everything removed can be restored at once (IOS_MODIFICATIONS.md)
languages_in_use() {
    ios 'cat /var/mobile/Library/Preferences/.GlobalPreferences.plist' 2>/dev/null | python3 -I -c '
import plistlib, re, sys
keep = {"en"} | set(sys.argv[1].lower().split())
try:
    d = plistlib.loads(sys.stdin.buffer.read())
    for v in list(d.get("AppleLanguages") or []) + list(d.get("AppleKeyboards") or []) + [d.get("AppleLocale") or ""]:
        m = re.match(r"[A-Za-z]{2,3}", str(v))
        if m: keep.add(m.group(0).lower())
        if str(v).lower().startswith("zh"): keep.update(("zh", "zh-hans", "zh-hant"))
except Exception:
    pass
print(" ".join(sorted(keep)))' "${KEEP_EXTRA:-}"
}

# "NAME KB" of every dictionary bundle that would be removed
dict_plan() {
    local keep="$1"
    ios_du "$LD" | grep ' RequiredAssets_.*\.bundle$' | python3 -I -c '
import sys
keep = set(sys.argv[1].split())
for l in sys.stdin:
    kb, name = l.split(None, 1); name = name.strip()
    lang = name[len("RequiredAssets_"):-len(".bundle")].lower()
    if lang in keep or lang.split("-")[0] in keep and lang not in ("zh-hans", "zh-hant"):
        continue
    print(name, kb)' "$keep"
}

cmd_dict_plan() {
    connect
    local keep plan total
    keep=$(languages_in_use)
    plan=$(dict_plan "$keep")
    total=$(echo "$plan" | awk '{ s += $2 } END { print s + 0 }')
    say "languages in use (their dictionaries stay): $keep"
    echo "$plan" | awk '{ printf "    %-36s %6.1f MiB\n", $1, $2 / 1024 }'
    say "$(echo "$plan" | grep -c .) dictionaries, $((total / 1024)) MiB; System has $(( $(free_kb) / 1024 )) MiB free now"
}

cmd_dict_backup() {
    connect
    mkdir -p "$BK"
    local tarf="$BK/LinguisticData-$(date +%Y%m%d).tar" n_ios n_tar
    ios 'which tar >/dev/null 2>&1' || fail "this iOS has no tar: the backup would have to go file by file (not written yet)"
    say "copying $LD to $tarf"
    ios "tar -cf - -C /System/Library LinguisticData" > "$tarf.part"
    n_ios=$(ios "find $LD -type f" | grep -c .)
    n_tar=$(tar -tf "$tarf.part" | grep -c -v '/$')
    note "files on iOS: $n_ios; in the archive: $n_tar; $(du -m "$tarf.part" | cut -f1) MiB"
    [ "$n_ios" = "?" ] || [ "$n_ios" = "$n_tar" ] || fail "the archive does not hold what iOS lists: kept as $tarf.part, not trusted"
    # (a second witness exists: the image of System that Linux read off the
    # flash on 2026-12-03, ipad-runs/20261203-nand/ios-system.hfsx)
    mv "$tarf.part" "$tarf"
    sha256sum "$tarf" > "$tarf.sha256"
    ln -sfn "$(basename "$tarf")" "$BK/LinguisticData.tar"
    record "dict-backup: $tarf ($n_tar files, sha256 $(cut -c1-16 "$tarf.sha256")...)"
    say "backup done: $tarf"
}

backup_or_fail() { [ -s "$BK/LinguisticData.tar" ] || fail "no backup yet: $0 dict-backup"; }

# a tar on stdin -> one hash over the sorted (name, contents) of the regular
# files under PREFIX: the same for two archives in different orders
tar_digest() {
    python3 -I -c '
import hashlib, sys, tarfile
t = tarfile.open(fileobj=sys.stdin.buffer, mode="r|")
rows = []
for m in t:
    n = m.name.lstrip("./")
    if m.isfile() and (n == sys.argv[1] or n.startswith(sys.argv[1] + "/")):
        rows.append(n + " " + hashlib.sha256(t.extractfile(m).read()).hexdigest())
print(hashlib.sha256("\n".join(sorted(rows)).encode()).hexdigest(), len(rows))' "$1"
}

# remove one bundle, restore it from the backup, compare every file with the archive
cmd_dict_rehearse() {
    connect; backup_or_fail; system_rw
    local b="${1:-RequiredAssets_cy.bundle}" want got
    tar -tf "$BK/LinguisticData.tar" "LinguisticData/$b/" >/dev/null 2>&1 || fail "$b is not in the backup"
    want=$(tar_digest "LinguisticData/$b" < "$BK/LinguisticData.tar")
    say "rehearsal with $b: remove, restore from the backup, compare"
    ios "rm -rf '${LD:?}/${b:?}' && ! [ -e '$LD/$b' ]" || fail "could not remove $b"
    # the bundle's own members, re-packed from the archive and unpacked by iOS
    python3 -I - "$BK/LinguisticData.tar" "LinguisticData/$b" <<'PY' | ios "tar -xpf - -C /System/Library"
import sys, tarfile
src = tarfile.open(sys.argv[1])
out = tarfile.open(fileobj=sys.stdout.buffer, mode='w|', format=tarfile.PAX_FORMAT)
for m in src:
    if m.name == sys.argv[2] or m.name.startswith(sys.argv[2] + '/'):
        out.addfile(m, src.extractfile(m) if m.isfile() else None)
out.close()
PY
    got=$(ios "tar -cf - -C /System/Library 'LinguisticData/$b'" | tar_digest "LinguisticData/$b")
    [ "$got" = "$want" ] || fail "$b came back different ($got, not $want): look before going on"
    record_ios "dict-rehearse: $b removed and restored from the backup, contents equal"
    say "ok: $b removed, restored, contents equal -- the way back works"
}

cmd_dict_remove() {
    connect; backup_or_fail; system_rw
    local keep plan total before after
    keep=$(languages_in_use)
    plan=$(dict_plan "$keep")
    [ -n "$plan" ] || { say "nothing to remove"; return 0; }
    total=$(echo "$plan" | awk '{ s += $2 } END { print s + 0 }')
    before=$(free_kb)
    say "removing $(echo "$plan" | grep -c .) dictionaries ($((total / 1024)) MiB); kept: $keep"
    for b in $(echo "$plan" | awk '{ print $1 }'); do
        tar -tf "$BK/LinguisticData.tar" "LinguisticData/$b/" >/dev/null 2>&1 || fail "$b is not in the backup: stopping"
        ios "rm -rf '${LD:?}/${b:?}'"
    done
    ios "mkdir -p $SLATE"
    echo "$plan" | awk '{ print $1 }' | ios "cat > $SLATE/REMOVED-FROM-IOS.txt"
    after=$(free_kb)
    record_ios "dict-remove: $(echo "$plan" | awk '{ printf "%s ", $1 }') -- System free $((before / 1024)) -> $((after / 1024)) MiB; backup $BK/LinguisticData.tar"
    say "System: $((before / 1024)) MiB free before, $((after / 1024)) MiB now"
}

cmd_dict_restore() {
    connect; backup_or_fail; system_rw
    local need free
    need=$(( $(stat -c%s "$BK/LinguisticData.tar") / 1024 ))
    free=$(free_kb)
    note "System: $((free / 1024)) MiB free; the whole of LinguisticData is $((need / 1024)) MiB (what is still there is overwritten in place)"
    say "putting LinguisticData back from $BK/LinguisticData.tar"
    ios "tar -xpf - -C /System/Library" < "$BK/LinguisticData.tar"
    ios "rm -f ${SLATE:?}/REMOVED-FROM-IOS.txt; true"
    record_ios "dict-restore: LinguisticData restored from $BK/LinguisticData.tar"
    say "restored"
}

# ---------------------------------------------------------------- loader ---
cmd_loader_test() {
    local ibec="$ROOT/build/k93/bootchain-v2/iBEC.sigpatched" kl="$ROOT/build/cache/kloader" out="$ROOT/build/k93/pcless"
    [ -s "$ibec" ] && [ -s "$kl" ] || fail "no boot chain: ./cascadia k93 firmware"
    mkdir -p "$out"
    say "iBEC that stays in Recovery when its boot fails (patch-ibec-upgrade.py --stay)"
    python3 "$ROOT/scripts/patch-ibec-upgrade.py" --stay "$ibec" "$out/iBEC.stay" | sed 's/^/  /'
    connect
    ios "ls /kernelcache /devicetree 2>/dev/null" | grep -q . \
        && note "note: boot files are already on System: this test would boot them; it is for before they are there"
    say "kloader and the iBEC to /var/tmp (not System), then kloader"
    ios "cat > /var/tmp/slate-kloader && chmod 755 /var/tmp/slate-kloader" < "$kl"
    ios "cat > /var/tmp/slate-iBEC.stay" < "$out/iBEC.stay"
    record "loader-test: kloader + iBEC.stay started from /var/tmp"
    note "the screen goes dark; if nothing happens in 30 s, press Home once"
    ios "trap '' HUP PIPE; sync; /var/tmp/slate-kloader /var/tmp/slate-iBEC.stay </dev/null >/var/tmp/slate-kloader.log 2>&1 &" || true
    local t0=$SECONDS mode=
    while [ $((SECONDS - t0)) -lt 900 ]; do
        mode=$(python3 "$REPO/lib/appleusb.py" mode 2>/dev/null || true)
        [ "$mode" = Recovery ] && break
        sleep 3
    done
    if [ "$mode" != Recovery ]; then
        record "loader-test: no Recovery device in 15 minutes (mode: ${mode:-none})"
        fail "no Recovery device after 15 minutes.  If iOS is back by itself the hand-over failed (a kloader failure and
a failed boot look the same); if the screen is dark, hold Power + Home ten seconds: iOS restarts, nothing was written"
    fi
    say "Recovery after $((SECONDS - t0)) s: kloader starts this iBEC on this iOS"
    python3 "$REPO/lib/appleusb.py" query 2>&1 | sed 's/^/    /' | grep -v -i -E "ECID|SRNM|IMEI" || true
    record "loader-test: Recovery after $((SECONDS - t0)) s -- passed"
    say "sending the iPad back to iOS (it will need Carbon again)"
    python3 "$REPO/lib/appleusb.py" cmd reboot || true
}

# ----------------------------------------------------------------- store ---
cmd_boot_install() {
    record "boot-install: tools/k93-pcless.sh install"
    # The port's installer writes each file beside the old one and renames
    # when all are whole.  The kernel is 38 MB and System has 10 MiB free
    # since the data seed went in: there is no room for two.  /kernelcache
    # at the root is Slate OS's own file (iOS starts from its own, elsewhere),
    # so the old one goes first; until the new one is in place the tablet
    # can only be started from the computer.
    [ -s "$ROOT/build/k93/pcless/kernelcache" ] || bash "$ROOT/tools/k93-pcless.sh" build
    connect; system_rw
    ios "rm -f /kernelcache.new /ramdisk.new /devicetree.new"       # left by an installation that ran out of room
    local free need
    free=$(free_kb); need=$(( $(stat -c%s "$ROOT/build/k93/pcless/kernelcache") / 1024 ))
    if [ "$free" -lt $((need + 4096)) ]; then
        ios "ls -l /kernelcache 2>/dev/null; rm -f /kernelcache; sync"
        record_ios "boot-install: the old /kernelcache removed first (System had $((free / 1024)) MiB free, the new kernel is $((need / 1024)) MiB)"
    fi
    bash "$ROOT/tools/k93-pcless.sh" install
    ios "[ -s /kernelcache ] && [ ! -e /kernelcache.new ]" || fail "/kernelcache is not in place: the tablet starts only from the computer until boot-install succeeds"
    record "boot-install: done (/kernelcache /ramdisk /devicetree /usr/local/cascadia /usr/bin/linux)"
}

# Only the kernel.  boot-install rebuilds and replaces all six start files,
# the patched loader among them; after a kernel change only /kernelcache
# differs, and the loader, the device tree and the `linux` command that are
# known to work are better left exactly as they are.  The kernel being
# replaced is kept twice: on the computer ($KEEP) and on the iPad's Data
# partition ($IKEEP), from where kernel-restore puts it back with no file
# from the computer.  System has no room for two kernels, so between the
# removal and the rename the tablet starts only from the computer.
KEEP="${KEEP:-$ART/kernel-keep}"
IKEEP=/private/var/slate-recovery
cmd_kernel_install() {
    local new="${1:-$ROOT/build/k93/pcless-new/kernelcache}"
    [ -s "$new" ] || fail "no $new (scripts/make-pcless.py --out a new directory)"
    connect; system_rw
    ios "[ -x /usr/bin/linux ] && [ -s /usr/local/cascadia/iBEC.upgrade ] && [ -s /devicetree ] && [ -s /ramdisk ]" \
        || fail "the start files are not all on the iPad: $0 boot-install"
    local newsha oldsha name got
    newsha=$(sha256sum "$new" | cut -d' ' -f1)
    mkdir -p "$KEEP"
    if ios "[ -s /kernelcache ]"; then
        ios "cat /kernelcache" > "$KEEP/incoming"
        oldsha=$(sha256sum "$KEEP/incoming" | cut -d' ' -f1)
        if [ "$oldsha" = "$newsha" ]; then rm -f "$KEEP/incoming"; note "this kernel is already installed (sha256 ${newsha:0:16}...)"; return 0; fi
        name="kernelcache-${oldsha:0:16}"
        mv "$KEEP/incoming" "$KEEP/$name"
        note "the installed kernel kept on the computer: $KEEP/$name"
        ios "mkdir -p $IKEEP && cp /kernelcache $IKEEP/$name.new"
        got=$(ios "cat $IKEEP/$name.new" | sha256sum | cut -d' ' -f1)
        [ "$got" = "$oldsha" ] || { ios "rm -f ${IKEEP:?}/$name.new"; fail "the copy on the iPad's Data partition is not whole: nothing replaced"; }
        ios "mv $IKEEP/$name.new $IKEEP/$name"
        note "and on the iPad: $IKEEP/$name"
        record_ios "kernel-install: /kernelcache (sha256 ${oldsha:0:16}...) kept as $IKEEP/$name and on the computer"
        ios "rm -f /kernelcache /kernelcache.new; sync"
    fi
    put "$new" /kernelcache
    ios "chown root:wheel /kernelcache; chmod 644 /kernelcache"
    record_ios "kernel-install: /kernelcache is now sha256 ${newsha:0:16}... ($(stat -c%s "$new") bytes); nothing else changed"
    settle
}

cmd_kernel_restore() {
    connect
    local name="${1:-}" got
    if [ -z "$name" ]; then ios "ls -l $IKEEP 2>/dev/null; true"; return 0; fi
    ios "[ -s $IKEEP/$name ]" || fail "no $IKEEP/$name on the iPad"
    system_rw
    ios "rm -f /kernelcache /kernelcache.new; sync; cp $IKEEP/$name /kernelcache.new"
    got=$(ios "cat /kernelcache.new" | sha256sum | cut -d' ' -f1)
    [ "kernelcache-${got:0:16}" = "$name" ] || { ios "rm -f /kernelcache.new"; fail "the copy did not arrive whole: /kernelcache is absent, start from the computer and run kernel-install"; }
    ios "mv /kernelcache.new /kernelcache; chown root:wheel /kernelcache; chmod 644 /kernelcache"
    record_ios "kernel-restore: /kernelcache is $name again"
    settle
}

cmd_boot_remove() {
    bash "$ROOT/tools/k93-pcless.sh" remove
    record "boot-remove: done"
}

cmd_store_install() {
    [ -s "$PACK/system.sfs" ] && [ -s "$PACK/ramdisk.img" ] && [ -s "$PACK/MANIFEST.sha256" ] \
        || fail "no packed store in $PACK: android/scripts/standalone.sh pack"
    ( cd "$PACK" && sha256sum -c --quiet MANIFEST.sha256 ) || fail "$PACK does not match its manifest"
    connect; system_rw
    local need free have f
    need=$(( $(du -sk --apparent-size "$PACK" | cut -f1) ))
    free=$(free_kb)
    have=$(ios_du "$SLATE" | awk '{ s += $1 } END { print s + 0 }')
    note "System: $((free / 1024)) MiB free (+ $((have / 1024)) MiB of an older /slate); needed $((need / 1024)) MiB + $((MARGIN_KB / 1024)) MiB left free"
    [ $((free + have)) -gt $((need + MARGIN_KB)) ] || fail "not enough room on System: dict-plan / dict-remove first"
    ios "mkdir -p $SLATE/gpu/sgx2d"
    # the old image goes first: there is no room for two
    ios "rm -f ${SLATE:?}/system.sfs ${SLATE:?}/data-seed.sfs"
    say "copying the store to $SLATE"
    ( cd "$PACK" && find . -type f ! -name MANIFEST.sha256 | sed 's|^\./||' | sort ) | while read -r f; do
        put "$PACK/$f" "$SLATE/$f" </dev/null
    done
    put "$PACK/MANIFEST.sha256" "$SLATE/MANIFEST.sha256"
    record_ios "store-install: $(cd "$PACK" && ls | tr '\n' ' ') -- $((need / 1024)) MiB; System free now $(( $(free_kb) / 1024 )) MiB"
    settle
    say "done: Android's store is on the iPad ($SLATE)"
}

# the data seed alone (the rest of the store is there): small, and replaced
# more often than the system image
cmd_seed_install() {
    [ -s "$PACK/data-seed.sfs" ] || fail "no $PACK/data-seed.sfs: android/scripts/standalone.sh seed"
    connect; system_rw
    ios "[ -s $SLATE/system.sfs ]" || fail "no store on the iPad yet: $0 store-install"
    local need free
    need=$(( $(stat -c%s "$PACK/data-seed.sfs") / 1024 ))
    ios "rm -f ${SLATE:?}/data-seed.sfs ${SLATE:?}/data-seed.sfs.new"
    free=$(free_kb)
    note "System: $((free / 1024)) MiB free; the seed is $((need / 1024)) MiB; ${SEED_MARGIN_KB:-8192} KB are left free at least"
    [ "$free" -gt $((need + ${SEED_MARGIN_KB:-8192})) ] || fail "not enough room on System for the seed"
    put "$PACK/data-seed.sfs" "$SLATE/data-seed.sfs"
    ( cd "$PACK" && find . -type f ! -name MANIFEST.sha256 ! -name '*.log' | sort | xargs sha256sum > MANIFEST.sha256 )
    put "$PACK/MANIFEST.sha256" "$SLATE/MANIFEST.sha256"
    record_ios "seed-install: data-seed.sfs ($((need / 1024)) MiB, sha256 $(sha256sum "$PACK/data-seed.sfs" | cut -c1-16)...); System free now $(( $(free_kb) / 1024 )) MiB"
    settle
}

# Android's ramdisk alone (init, its scripts, the SELinux policy): 1 MB
cmd_ramdisk_install() {
    [ -s "$PACK/ramdisk.img" ] || fail "no $PACK/ramdisk.img"
    ( cd "$PACK" && sha256sum -c --quiet MANIFEST.sha256 ) || fail "$PACK does not match its manifest"
    connect; system_rw
    ios "[ -s $SLATE/system.sfs ]" || fail "no store on the iPad yet: $0 store-install"
    put "$PACK/ramdisk.img" "$SLATE/ramdisk.img"
    put "$PACK/MANIFEST.sha256" "$SLATE/MANIFEST.sha256"
    record_ios "ramdisk-install: ramdisk.img (sha256 $(sha256sum "$PACK/ramdisk.img" | cut -c1-16)...)"
    settle
}

cmd_store_remove() {
    connect; system_rw
    ios "rm -rf ${SLATE:?}/system.sfs ${SLATE:?}/ramdisk.img ${SLATE:?}/gpu ${SLATE:?}/data-seed.sfs ${SLATE:?}/MANIFEST.sha256; sync"
    record_ios "store-remove: /slate emptied (CHANGES.txt and REMOVED-FROM-IOS.txt kept)"
    say "removed; System has $(( $(free_kb) / 1024 )) MiB free"
}

cmd_status() {
    connect
    ios "df -k /" | tail -1
    ios "ls -la /kernelcache /ramdisk /devicetree /usr/bin/linux 2>&1; ls -la /usr/local/cascadia $SLATE $SLATE/gpu/sgx2d 2>&1; true"
    echo "removed from iOS: $(ios "cat $SLATE/REMOVED-FROM-IOS.txt 2>/dev/null; true" | tr '\n' ' ')"
    ios "cat $SLATE/CHANGES.txt 2>/dev/null; true" | tail -n 12
}

# never `linux -w`: that is for a Linux that writes System, and none here does
cmd_start() {
    connect
    ios "[ -x /usr/bin/linux ]" || fail "no /usr/bin/linux on iOS: $0 boot-install"
    record "start: linux"
    note "the screen goes dark; if nothing happens in 30 s, press Home once"
    ios "trap '' HUP PIPE; /usr/bin/linux </dev/null >/var/tmp/slate-linux.out 2>&1 &" || true
}

cmd_handover_install() {
    connect; system_rw
    ios "[ -x /usr/bin/linux ] && [ -s $SLATE/system.sfs ]" || fail "boot-install and store-install first"
    ios "mkdir -p /usr/local/cascadia"
    put "$REPO/android/ios/slate-handover" /usr/local/cascadia/slate-handover
    ios "chmod 755 /usr/local/cascadia/slate-handover"
    put "$REPO/android/ios/org.slateos.handover.plist" /Library/LaunchDaemons/org.slateos.handover.plist
    ios "chown root:wheel /Library/LaunchDaemons/org.slateos.handover.plist; chmod 644 /Library/LaunchDaemons/org.slateos.handover.plist"
    record_ios "handover-install: /usr/local/cascadia/slate-handover, /Library/LaunchDaemons/org.slateos.handover.plist (not loaded now: it runs at the next jailbreak)"
    settle
}

cmd_handover_remove() {
    connect; system_rw
    ios "launchctl unload /Library/LaunchDaemons/org.slateos.handover.plist 2>/dev/null; rm -f /Library/LaunchDaemons/org.slateos.handover.plist /usr/local/cascadia/slate-handover; sync"
    record_ios "handover-remove: done"
}

# The daemon's three guards, run under launchd on the jailbroken iOS the way
# the jailbreak runs it (launchctl load), without handing over: each case
# must leave its line in the daemon's log.
HO_PLIST=/Library/LaunchDaemons/org.slateos.handover.plist
HO_LOG=/var/log/slate-handover.log
HO_STATE=/var/root/slate-handover
HO_STAY=/var/mobile/Media/Slate/stay-in-ios
ho_run() {      # load the daemon, wait $1 s, print the log lines it added
    local before
    before=$(ios "grep -c . $HO_LOG 2>/dev/null; true" | tail -1)
    ios "launchctl unload $HO_PLIST 2>/dev/null; launchctl load $HO_PLIST"
    sleep "$1"
    ios "sed -n '$((before + 1)),\$p' $HO_LOG 2>/dev/null"
}
cmd_handover_test() {
    local out pass=0
    connect
    ios "[ -s $HO_PLIST ] && [ -x /usr/local/cascadia/slate-handover ]" || fail "not installed: $0 handover-install"
    ios "mkdir -p /var/mobile/Media/Slate $HO_STATE"

    say "1. the stay-in-iOS switch"
    ios "touch $HO_STAY; rm -f $HO_STATE/last"
    out=$(ho_run 5); note "${out:-(no line)}"
    case "$out" in *"stay-in-ios: staying"*) pass=$((pass + 1)); note "ok" ;; *) note "FAILED" ;; esac

    say "2. no second hand-over within ten minutes of the last"
    ios "rm -f $HO_STAY; echo \$((\$(date +%s) - 120)) > $HO_STATE/last"
    out=$(ho_run 5); note "${out:-(no line)}"
    case "$out" in *"s ago and iOS is back: staying"*) pass=$((pass + 1)); note "ok" ;; *) note "FAILED" ;; esac

    say "3. the switch set during the daemon's 25 s of patience"
    ios "rm -f $HO_STAY $HO_STATE/last"
    ios "launchctl unload $HO_PLIST 2>/dev/null; launchctl load $HO_PLIST"
    sleep 8
    ios "touch $HO_STAY"
    sleep 24
    out=$(ios "sed -n '\$p' $HO_LOG"); note "${out:-(no line)}"
    if ios "[ ! -e $HO_STATE/last ]" && case "$out" in *"stay-in-ios: staying"*) true ;; *) false ;; esac; then
        pass=$((pass + 1)); note "ok (and no hand-over was recorded)"
    else note "FAILED"; fi

    say "4. one loader for each start of iOS"
    local keep
    keep=$(ios "cat $HO_STATE/boot 2>/dev/null; true")
    ios "rm -f $HO_STAY $HO_STATE/last; sysctl -n kern.boottime | sed -n 's/^{ sec = \\([0-9]*\\),.*/\\1/p' > $HO_STATE/boot"
    out=$(ho_run 5); note "${out:-(no line)}"
    case "$out" in *"a loader already ran since iOS started"*) pass=$((pass + 1)); note "ok" ;; *) note "FAILED" ;; esac
    # put the record back as it was: no loader has run because of this test
    if [ -n "$keep" ]; then ios "echo $keep > $HO_STATE/boot"; else ios "rm -f $HO_STATE/boot"; fi

    ios "touch $HO_STAY; launchctl unload $HO_PLIST 2>/dev/null; true"
    record "handover-test: $pass of 4 guards behaved (iOS left with stay-in-ios set)"
    say "$pass of 4; iOS is left with the switch set ($0 go arms the hand-over)"
    [ $pass = 4 ]
}

# The real thing from here, as the jailbreak would do it: load the daemon
# with nothing in its way.  25 s later the screen goes dark; press Home.
cmd_handover_fire() {
    connect
    ios "rm -f $HO_STAY $HO_STATE/last; launchctl unload $HO_PLIST 2>/dev/null; launchctl load $HO_PLIST"
    record "handover-fire: daemon loaded with no guard in its way"
    say "the daemon is loaded: when iOS has settled (25 s to 8 min) the screen goes dark; then press Home once"
}

cmd_handover_log() { connect; ios "cat $HO_LOG 2>/dev/null; echo; echo last: \$(cat $HO_STATE/last 2>/dev/null); ls $HO_STAY 2>/dev/null"; }

# Catch the next jailbreak for maintenance: the daemon waits 25 s before it
# hands over, and sshd is loaded with it, so the switch can still be set.
cmd_hold() {
    local t0=$SECONDS max="${1:-1800}"
    say "waiting for jailbroken iOS on the cable (up to $max s), to keep it in iOS"
    until ( connect >/dev/null 2>&1 && ios "mkdir -p /var/mobile/Media/Slate && touch /var/mobile/Media/Slate/stay-in-ios" ) 2>/dev/null; do
        [ $((SECONDS - t0)) -lt "$max" ] || fail "no jailbroken iOS within $max s"
        sleep "${HOLD_EVERY:-2}"    # the daemon waits 25 s at least: up to 10 is safe
    done
    record "hold: stay-in-ios set $((SECONDS - t0)) s after the wait began"
    say "iOS stays: the switch was set after $((SECONDS - t0)) s"
}

# The dark screen under the loader tells the owner nothing; the cable does.
# Passive on purpose: a login to iOS raises the load the daemon is waiting
# to see fall.
ios_on_usb() { lsusb 2>/dev/null | grep -q -E 'ID 05ac:12[9a][0-9a-f]'; }
desk() { command -v notify-send >/dev/null 2>&1 && notify-send -u critical -t 0 "Slate OS" "$1" 2>/dev/null || true; }
cmd_handover_watch() {
    local t0=$SECONDS max="${1:-3600}" seen gone=0
    say "$(date +%T) watching the cable (up to $max s)"
    until ios_on_usb; do
        [ $((SECONDS - t0)) -lt "$max" ] || fail "no iOS on the cable within $max s"
        sleep 1
    done
    seen=$SECONDS
    say "$(date +%T) iOS is on the cable"
    while [ $gone -lt 3 ]; do
        [ $((SECONDS - t0)) -lt "$max" ] || fail "iOS is still on the cable after $max s: no hand-over"
        if ios_on_usb; then gone=0; else gone=$((gone + 1)); fi
        sleep 1
    done
    say "$(date +%T) the tablet left USB, $((SECONDS - seen - 3)) s after iOS appeared: PRESS HOME ONCE"
    record "handover-watch: left USB $((SECONDS - seen - 3)) s after iOS appeared on the cable"
    desk "The iPad is asleep under the loader: press Home once"
}
cmd_linux_wait() {
    local t0=$SECONDS max="${1:-1800}" ip="${SLATE_IPAD:-10.55.0.2}"
    local s=(ssh -i "$HOME/.ssh/cascadia" -o ConnectTimeout=5 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR "root@$ip")
    until "${s[@]}" true 2>/dev/null; do
        if ios_on_usb; then fail "$(date +%T) iOS is back on the cable: the hand-over did not happen"; fi
        [ $((SECONDS - t0)) -lt "$max" ] || fail "no Slate OS on the cable within $max s (no Home press, or a hung wake: Power+Home 10 s)"
        sleep 2
    done
    say "$(date +%T) Slate OS answers on the cable ($((SECONDS - t0)) s into this wait)"
    record "linux-wait: Slate OS answered after $((SECONDS - t0)) s"
    until [ "$("${s[@]}" "/usr/local/bin/slate-android shell getprop sys.boot_completed" 2>/dev/null | tr -d '\r')" = 1 ]; do
        [ $((SECONDS - t0)) -lt "$max" ] || fail "Slate OS is up but Android has not finished booting within $max s"
        sleep 5
    done
    say "$(date +%T) Android has booted: $("${s[@]}" '/usr/local/bin/slate-android status 2>&1 | grep -E "^store:"; cut -d" " -f1 /proc/uptime' | tr '\n' ' ')"
}

# ------------------------------------------------------------ the launcher ---
LA_APP=/Applications/SlateOS.app
LA_PLIST=/Library/LaunchDaemons/org.slateos.launch.plist
LA_REQ=/var/mobile/Library/Slate/launch-request
LA_OFF=/var/mobile/Media/Slate/launcher-off
cmd_launcher_install() {
    local src="$REPO/android/ios/launcher" art f
    connect; system_rw
    ios "[ -x /usr/bin/linux ] && [ -s /kernelcache ] && [ -s $SLATE/system.sfs ]" || fail "boot-install and store-install first"
    art=$(mktemp -d /tmp/slate-launcher-art.XXXXXX)
    python3 -I "$src/make-art.py" "$art"
    ios "mkdir -p $LA_APP /usr/local/cascadia /var/mobile/Library/Slate /var/mobile/Media/Slate"
    put "$src/SlateOS.app/Info.plist" $LA_APP/Info.plist
    put "$src/SlateOS.app/SlateOS" $LA_APP/SlateOS
    for f in "$art"/*.png; do put "$f" "$LA_APP/$(basename "$f")"; done
    rm -rf "${art:?}"
    ios "chown -R root:wheel $LA_APP; chmod 755 $LA_APP $LA_APP/SlateOS; chown mobile:mobile /var/mobile/Library/Slate"
    put "$src/slate-launch" /usr/local/cascadia/slate-launch
    ios "chmod 755 /usr/local/cascadia/slate-launch"
    put "$src/org.slateos.launch.plist" $LA_PLIST
    ios "chown root:wheel $LA_PLIST; chmod 644 $LA_PLIST; launchctl load $LA_PLIST"
    ios "if [ -x /usr/bin/su ] || [ -x /bin/su ]; then su mobile -c uicache; else uicache; fi" || note "uicache complained: the icon may need a restart of iOS to appear"
    record_ios "launcher-install: $LA_APP, /usr/local/cascadia/slate-launch, $LA_PLIST (loaded); slate-handover untouched"
    settle
}

cmd_launcher_remove() {
    connect; system_rw
    ios "launchctl unload $LA_PLIST 2>/dev/null; rm -f $LA_PLIST /usr/local/cascadia/slate-launch $LA_REQ; rm -rf /Applications/SlateOS.app; rmdir /var/mobile/Library/Slate 2>/dev/null; true"
    ios "if [ -x /usr/bin/su ] || [ -x /bin/su ]; then su mobile -c uicache; else uicache; fi" || true
    record_ios "launcher-remove: done"
    settle
}

# Two of the helper's guards on the iPad itself, neither of which can hand
# over if it works, and with launcher-off set again should the second not.
cmd_launcher_test() {
    connect
    ios "[ -s $LA_PLIST ] && [ -x /usr/local/cascadia/slate-launch ]" || fail "not installed: $0 launcher-install"
    local before after
    lines() { ios "cat $HO_LOG 2>/dev/null; true" | grep -c 'launcher:' || true; }
    ask() { ios "if [ -x /usr/bin/su ] || [ -x /bin/su ]; then su mobile -c 'date +%s > $LA_REQ'; else date +%s > $LA_REQ; chown mobile:mobile $LA_REQ; fi"; }
    say "1: switched off (launcher-off), a request as the ordinary user"
    before=$(lines)
    ios "touch $LA_OFF"; ask; sleep 5
    ios "cat $HO_LOG" | grep 'launcher:' | tail -n 1
    after=$(lines)
    [ "$after" -gt "$before" ] && ios "[ ! -e $LA_REQ ]" && note "ok: launchd started the helper, the helper refused and took the request away" \
        || { note "FAILED: the helper did not answer (launcher-off stays set)"; return 1; }
    say "2: a request withdrawn inside the 15 s"
    sleep 12                                     # launchd starts a job at most once in 10 s
    before=$(lines)
    ios "rm -f $LA_OFF"; ask; sleep 4
    ios "rm -f $LA_REQ; [ ! -e $LA_REQ ]" || { ios "touch $LA_OFF"; fail "could not withdraw: launcher-off set"; }
    sleep 16
    ios "cat $HO_LOG" | grep 'launcher:' | tail -n 1
    if ios "cat $HO_LOG" | grep 'launcher:' | tail -n 1 | grep -q 'request withdrawn'; then
        note "ok: withdrawn, no hand-over"
    else
        ios "touch $LA_OFF"; note "FAILED: no 'request withdrawn' in the log; launcher-off set"; return 1
    fi
    record_ios "launcher-test: switched-off and withdrawn requests both refused under launchd"
}

# ----------------------------------------------------- the native launcher ---
L2_APP=/Applications/SlateLauncher.app
L2_PLIST=/Library/LaunchDaemons/org.slateos.launch2.plist
L2_HELPER=/usr/local/cascadia/slate-launch2
L2_DIR=/var/mobile/Library/Slate
L2_DRY=/var/root/slate-handover/dry-run
as_mobile() { ios "cd /; su mobile -c '$1'"; }
cmd_launcher2_install() {
    local src="$REPO/android/ios/native-launcher" art f
    [ -s "$src/prebuilt/SlateLauncher" ] || fail "no $src/prebuilt/SlateLauncher (build.sh)"
    connect; system_rw
    ios "[ -x /usr/bin/linux ] && [ -s /kernelcache ] && [ -s $SLATE/system.sfs ]" || fail "boot-install and store-install first"
    ios "command -v ldid >/dev/null" || fail "no ldid on the iPad to sign the app with"
    art=$(mktemp -d /tmp/slate-launcher2-art.XXXXXX)
    python3 -I "$src/make-art.py" "$art"
    ios "mkdir -p $L2_APP /usr/local/cascadia $L2_DIR /var/root/slate-handover; chown mobile:mobile $L2_DIR"
    put "$src/SlateLauncher.app/Info.plist" $L2_APP/Info.plist
    put "$src/prebuilt/SlateLauncher" $L2_APP/SlateLauncher
    ios "chmod 755 $L2_APP/SlateLauncher && ldid -S $L2_APP/SlateLauncher" || fail "ldid could not sign the app"
    for f in "$art"/*.png; do put "$f" "$L2_APP/$(basename "$f")"; done
    rm -rf "${art:?}"
    ios "chown -R root:wheel $L2_APP; chmod 755 $L2_APP"
    put "$src/slate-launch2" $L2_HELPER
    ios "chmod 755 $L2_HELPER"
    put "$src/org.slateos.launch2.plist" $L2_PLIST
    ios "chown root:wheel $L2_PLIST; chmod 644 $L2_PLIST; launchctl unload $L2_PLIST 2>/dev/null; launchctl load $L2_PLIST"
    as_mobile uicache || note "uicache complained: the icon may need a restart of iOS to appear"
    record_ios "launcher2-install: $L2_APP, $L2_HELPER, $L2_PLIST (loaded); the first launcher and slate-handover untouched"
    settle
}

cmd_launcher2_remove() {
    connect; system_rw
    ios "launchctl unload $L2_PLIST 2>/dev/null; rm -f $L2_PLIST $L2_HELPER $L2_DIR/launch2-request $L2_DIR/launch2-alive $L2_DIR/launch2-cancel $L2_DIR/launch2-status $L2_DRY; rm -rf /Applications/SlateLauncher.app; true"
    as_mobile uicache || true
    record_ios "launcher2-remove: done"
    settle
}

# The helper under launchd, as a dry run: the loader cannot run while
# $L2_DRY exists, and the flag stays if any step fails.
cmd_launcher2_test() {
    connect
    ios "[ -s $L2_PLIST ] && [ -x $L2_HELPER ]" || fail "not installed: $0 launcher2-install"
    local ok=1 id=$(( $(date +%s) % 1000000 ))
    l2_state() { ios "cat $L2_DIR/launch2-status 2>/dev/null; true" | sed -n -e "/^id=$1\$/,\$p" | sed -n 's/^state=//p'; }
    l2_wait() {                                  # ID STATE SECONDS
        local n=0 s=
        while [ $n -lt "$3" ]; do s=$(l2_state "$1"); [ "$s" = "$2" ] && return 0; sleep 1; n=$((n + 1)); done
        note "FAILED: wanted '$2' for request $1, have '${s:-nothing}'"; return 1
    }
    # Stands in for the app's heartbeat.  It stops when /tmp/l2-stop appears:
    # ending the ssh session does not end the loop on the iPad (2026-12-06:
    # one from an earlier test kept the file fresh for nine minutes, made the
    # helper take a closed app for an open one, and its truncating writes
    # made it take an open app for a closed one).
    l2_alive() { ios "cd /; rm -f /tmp/l2-stop; n=0; while [ \$n -lt $1 ] && [ ! -e /tmp/l2-stop ]; do su mobile -c 'date +%s > $L2_DIR/launch2-alive.t && mv $L2_DIR/launch2-alive.t $L2_DIR/launch2-alive'; sleep 1; n=\$((n + 1)); done" & ALIVE_PID=$!; }
    l2_alive_stop() {
        ios "touch /tmp/l2-stop; sleep 3; ps ax | grep 'launch2-alive' | grep -v grep | grep -q . && echo STRAY; rm -f /tmp/l2-stop; true" | grep -q STRAY && { note "FAILED: a heartbeat loop is still running on the iPad"; ok=0; }
        wait "$ALIVE_PID" 2>/dev/null || true
    }
    ios "mkdir -p /var/root/slate-handover && touch $L2_DRY && rm -f $L2_DIR/launch2-cancel"
    say "1: a check"
    as_mobile "echo check $id > $L2_DIR/launch2-request"
    if l2_wait $id ready 15 || l2_wait $id notready 2; then ios "sed -n -e '/^state=/p' -e '/^detail=/p' -e '/^load10=/p' -e '/^kernel=/p' $L2_DIR/launch2-status" | sed 's/^/    /'; else ok=0; fi
    say "2: a start with no app in front (no launch2-alive)"
    ios "ps ax | grep 'launch2-alive' | grep -v grep | grep -q ." && fail "a heartbeat loop from an earlier test is running on the iPad: stop it first"
    id=$((id + 1)); ios "rm -f $L2_DIR/launch2-alive"
    as_mobile "echo launch $id > $L2_DIR/launch2-request"
    if l2_wait $id cancelled 15 || l2_wait $id refused 2; then ios "sed -n 's/^detail=/    /p' $L2_DIR/launch2-status"; else ok=0; fi
    say "3: a start, cancelled after 4 s"
    id=$((id + 1)); l2_alive 12
    sleep 2
    as_mobile "echo launch $id > $L2_DIR/launch2-request"
    sleep 4
    as_mobile "echo $id test > $L2_DIR/launch2-cancel"
    if l2_wait $id cancelled 10 || l2_wait $id refused 2; then ios "sed -n 's/^detail=/    /p' $L2_DIR/launch2-status"; else ok=0; fi
    l2_alive_stop
    say "3b: a cancel for another request is ignored, an empty alive file is not the end"
    id=$((id + 1)); l2_alive 8
    sleep 2
    as_mobile "echo launch $id > $L2_DIR/launch2-request"
    sleep 2
    as_mobile "echo 1 old > $L2_DIR/launch2-cancel"
    sleep 3
    [ "$(l2_state $id)" = cancelled ] && { note "FAILED: cancelled by a cancel for another request"; ok=0; }
    as_mobile "echo $id test > $L2_DIR/launch2-cancel"
    if l2_wait $id cancelled 10; then ios "sed -n 's/^detail=/    /p' $L2_DIR/launch2-status"; else ok=0; fi
    l2_alive_stop
    say "4: a start nobody cancels, as a dry run (waits for iOS to be calm, 8 minutes at most)"
    id=$((id + 1)); l2_alive 520
    sleep 2
    as_mobile "echo launch $id > $L2_DIR/launch2-request"
    if l2_wait $id refused 510; then ios "sed -n -e 's/^detail=/    /p' -e 's/^waited=/    waited /p' $L2_DIR/launch2-status"; else ok=0; fi
    l2_alive_stop
    ios "cat $HO_LOG" | grep 'launcher2:' | tail -n 5 | sed 's/^/    /'
    if [ $ok = 1 ] && ios "cat $HO_LOG" | grep 'launcher2:' | tail -n 1 | grep -q 'dry run: would hand over'; then
        ios "rm -f $L2_DRY"
        record_ios "launcher2-test: check, no-app, cancel and dry-run start all as intended; dry-run flag removed"
    else
        note "FAILED: the dry-run flag stays set ($L2_DRY)"; return 1
    fi
}

cmd_launcher2_snaps() {
    local out="${1:?a directory for the pictures}" f
    connect
    mkdir -p "$out"
    for f in $(ios "ls $L2_DIR 2>/dev/null | grep '^snap-.*png\$'; true"); do ios "cat $L2_DIR/$f" > "$out/$f"; done
    ls -l "$out"
}

cmd_stay() { connect; ios "mkdir -p /var/mobile/Media/Slate && touch /var/mobile/Media/Slate/stay-in-ios"; record_ios "stay: iOS stays at the next jailbreak"; }
cmd_go()   { connect; ios "rm -f /var/mobile/Media/Slate/stay-in-ios"; record_ios "go: hand-over armed again"; }

c="${1:-}"; shift || true
case "$c" in
    probe) cmd_probe ;;
    loader-test) cmd_loader_test ;;
    dict-plan) cmd_dict_plan ;;
    dict-backup) cmd_dict_backup ;;
    dict-rehearse) cmd_dict_rehearse "$@" ;;
    dict-remove) cmd_dict_remove ;;
    dict-restore) cmd_dict_restore ;;
    boot-install) cmd_boot_install ;;
    boot-remove) cmd_boot_remove ;;
    kernel-install) cmd_kernel_install "$@" ;;
    kernel-restore) cmd_kernel_restore "$@" ;;
    store-install) cmd_store_install ;;
    seed-install) cmd_seed_install ;;
    ramdisk-install) cmd_ramdisk_install ;;
    store-remove) cmd_store_remove ;;
    status) cmd_status ;;
    start) cmd_start ;;
    handover-install) cmd_handover_install ;;
    handover-remove) cmd_handover_remove ;;
    handover-test) cmd_handover_test ;;
    handover-fire) cmd_handover_fire ;;
    handover-log) cmd_handover_log ;;
    launcher-install) cmd_launcher_install ;;
    launcher-remove) cmd_launcher_remove ;;
    launcher-test) cmd_launcher_test ;;
    launcher2-install) cmd_launcher2_install ;;
    launcher2-remove) cmd_launcher2_remove ;;
    launcher2-test) cmd_launcher2_test ;;
    launcher2-snaps) cmd_launcher2_snaps "$@" ;;
    stay) cmd_stay ;;
    hold) cmd_hold "$@" ;;
    handover-watch) cmd_handover_watch "$@" ;;
    linux-wait) cmd_linux_wait "$@" ;;
    go) cmd_go ;;
    *) sed -n '3,68p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
