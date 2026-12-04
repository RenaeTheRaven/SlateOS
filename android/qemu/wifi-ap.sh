#!/bin/sh
# An access point for Android's Wi-Fi to find, inside the emulator.
#
#   android/qemu/run.sh ssh 'sh -s' < android/qemu/wifi-ap.sh
#
# Runs on the emulator's outer Linux.  The kernel has two simulated radios
# (mac80211_hwsim): Android gets wlan0, and the second is renamed ap0 here
# -- before Android's Wi-Fi is switched on, so its HAL never sees it -- and
# made a WPA2 access point "SlateTest" (password slate-test-1234) by
# wpa_supplicant, with Android's own dnsmasq handing out addresses.
#
# The two radios share one network namespace, so traffic "through" the
# access point is not routed anywhere: this tests association, the 4-way
# handshake and DHCP, not Internet access over Wi-Fi.
set -e
SSID=${SSID:-SlateTest} PSK=${PSK:-slate-test-1234}
[ -d /sys/class/net/ap0 ] || {
    [ -d /sys/class/net/wlan1 ] || { echo "no wlan1: kernel without mac80211_hwsim?"; exit 1; }
    ip link set wlan1 down
    ip link set wlan1 name ap0
}
mkdir -p /run/slate-ap
cat > /run/slate-ap/ap.conf <<CONF
ctrl_interface=/run/slate-ap/ctrl
ap_scan=2
network={
    ssid="$SSID"
    mode=2
    frequency=2437
    key_mgmt=WPA-PSK
    proto=RSN
    pairwise=CCMP
    psk="$PSK"
}
CONF
[ -s /run/slate-ap/wpa.pid ] && kill "$(cat /run/slate-ap/wpa.pid)" 2>/dev/null || true
wpa_supplicant -B -i ap0 -D nl80211 -c /run/slate-ap/ap.conf -P /run/slate-ap/wpa.pid
ip addr replace 192.168.77.1/24 dev ap0
# Android's dnsmasq (the image has one for tethering), in Android's mount
# namespace because it is a bionic program; the network namespace is shared.
# Its stdin is netd's command pipe: at end-of-file it spins, so it is given
# one that never ends.
/usr/local/bin/slate-android shell 'mkdir -p /data/local/tmp/ap; [ -s /data/local/tmp/ap/pid ] && kill $(cat /data/local/tmp/ap/pid) 2>/dev/null;
    tail -f /dev/null | dnsmasq --keep-in-foreground --interface=ap0 --bind-interfaces --port=0 --no-resolv --no-poll \
        --dhcp-range=192.168.77.10,192.168.77.50,1h \
        --dhcp-leasefile=/data/local/tmp/ap/leases --pid-file=/data/local/tmp/ap/pid \
        --dhcp-authoritative >/data/local/tmp/ap/log 2>&1 &' || echo "dnsmasq: not started"
sleep 2
iw dev ap0 info | sed -n '1,8p'
