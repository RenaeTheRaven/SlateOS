#!/bin/sh
# The Wi-Fi chip's bus on the iPad: the host driver's buffer check and the
# launcher's guard, tested with the driver's fault injector
# (sdhci-apple-s5l.c, parameter `inject`).  Run on the tablet's Linux, with
# Android started and Wi-Fi joined:
#
#   sh wifibus-test.sh 1      a read left unread across a reset, then the check: must realign
#   sh wifibus-test.sh 2      the same with the check failing once: the next transfer must heal it
#   sh wifibus-test.sh 3      failing for good: the bus refuses data; the launcher's guard
#                             must restart the chip by itself (WIFI_GUARD=1)
#   sh wifibus-test.sh state  the counters and whether the gateway answers
#
# It prints no network names or addresses.
P=/sys/module/sdhci_apple_s5l/parameters
SA=/usr/local/bin/slate-android
[ -r $P/out_of_step ] || { echo "this kernel's SDIO driver has no counters (an older bundle)"; exit 1; }
counters() { echo "    realigned $(cat $P/realigned)  unaligned $(cat $P/unaligned)  out_of_step $(cat $P/out_of_step)  refused $(cat $P/refused)  errors $(cat $P/errors)"; }
gateway() {
    $SA shell 'gw=$(ip route show table all 2>/dev/null | grep "^default.*wlan0" | head -1 | cut -d" " -f3)
        if [ -z "$gw" ]; then echo "    wifi: no route on wlan0"
        elif ping -c 3 -W 2 "$gw" >/dev/null 2>&1; then echo "    wifi: the gateway answers"
        else echo "    wifi: the gateway does NOT answer"; fi' 2>&1 | tr -d '\r'
}
wait_s() { n=0; while [ $n -lt "$1" ]; do usleep 1000000; n=$((n + 1)); done; }
klog() { dmesg | grep -E "sdhci-apple-s5l|slate-android: wifi|brcmf" | tail -${1:-8} | sed 's/^/    | /' | cut -c1-170; }
case "${1:-state}" in
    state) counters; gateway ;;
    1|2|3)
        echo "before:"; counters; gateway
        mark=$(dmesg | wc -l)
        echo "inject $1 at $(cut -d' ' -f1 /proc/uptime) s"
        echo "$1" > $P/inject || { echo "the injector refused"; exit 1; }
        wait_s 3
        echo "3 s later:"; counters
        if [ "$1" = 3 ]; then
            n=0
            until dmesg | tail -n +$mark | grep -q "slate-android: wifi.*restart" || [ $n -ge 60 ]; do wait_s 2; n=$((n + 2)); done
            echo "the guard's word after about $n s:"
            dmesg | tail -n +$mark | grep "slate-android: wifi" | sed 's/^/    | /' | cut -c1-170
            n=0
            until [ "$(cat $P/out_of_step 2>/dev/null)" = N ] && $SA shell 'ip route show table all | grep -q "^default.*wlan0"' 2>/dev/null || [ $n -ge 90 ]; do wait_s 3; n=$((n + 3)); done
            echo "in step and routed again after about $n s more:"
        else
            wait_s 12
            echo "15 s later:"
        fi
        counters; gateway
        echo "kernel, since the injection:"
        dmesg | tail -n +$mark | grep -E "sdhci-apple-s5l|slate-android: wifi|brcmf|mmc" | grep -v -i "ssid" | tail -14 | sed 's/^/    | /' | cut -c1-170
        ;;
    *) sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
