#!/bin/sh
# BIND: the address to listen on; CLIENTS: who may mount, space-separated.
: "${BIND:=10.55.0.1}" "${PORT:=12049}" "${NBD_PORT:=12050}" "${CLIENTS:=10.55.0.2}"

# The cable's address exists only while the tablet runs Linux.  Wait for it
# instead of failing to bind and being restarted over and over.
until ip -4 -o addr show 2>/dev/null | grep -q " $BIND/"; do sleep 3; done

: > /etc/exports
for c in $CLIENTS; do
    printf '/store %s(rw,no_root_squash,insecure)\n' "$c" >> /etc/exports
done
echo "slate-store: /store on $BIND:$PORT for: $CLIENTS"

# The images as network block devices: "system" read-only, "data".  Opened
# when the tablet connects, so a new system.sfs is served from its next
# start.  nbd-server puts itself in the background; the loop starts it again
# if it is gone (its pid file, not `pidof`: a finished connection's process
# has the same name until it is reaped -- the container runs with --init
# so that it is).
mkdir -p /etc/nbd-server
printf '%s\n' $CLIENTS > /etc/nbd-server/allow
{
    printf '[generic]\n    listenaddr = %s\n    port = %s\n    allowlist = false\n' "$BIND" "$NBD_PORT"
    printf '[system]\n    exportname = /store/system.sfs\n    readonly = true\n'
    printf '    authfile = /etc/nbd-server/allow\n'
    printf '[data]\n    exportname = /store/data.img\n    flush = true\n    fua = true\n'
    printf '    authfile = /etc/nbd-server/allow\n'
    # a working copy of data.img while a data seed is being prepared
    # (android/scripts/standalone.sh seed-image)
    if [ -e /store/data-seed-work.img ]; then
        printf '[seed]\n    exportname = /store/data-seed-work.img\n    flush = true\n    fua = true\n'
        printf '    authfile = /etc/nbd-server/allow\n'
    fi
} > /etc/nbd-server/config
nbd_alive() {
    p=$(cat /run/nbd-server.pid 2>/dev/null) || return 1
    [ -n "$p" ] && [ "$(cat "/proc/$p/comm" 2>/dev/null)" = nbd-server ] \
        && ! grep -q '^State:.*Z' "/proc/$p/status" 2>/dev/null
}
( while :; do
      nbd_alive || nbd-server -C /etc/nbd-server/config -p /run/nbd-server.pid 2>/dev/null
      sleep 5
  done ) &
echo "slate-store: system.sfs and data.img as block devices on $BIND:$NBD_PORT"

# -d: stay in the foreground; -p: no portmapper (the client is told the
# ports); -t: TCP only; -n/-m: NFS and MOUNT on one port
exec unfsd -d -p -t -e /etc/exports -n "$PORT" -m "$PORT" -l "$BIND"
