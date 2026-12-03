#!/bin/sh
# Execute on the CT DUT. Output/RX quarantine survives until the forced reboot.
set -eu
[ "$#" -eq 4 ] || { echo 'usage: trial RESULT_DIR DELAY OWNER_IFINDEX PPE_INDEX' >&2; exit 2; }
out=$1
delay=$2
owner=$3
ppe=$4
case "$out" in /root/vxlan-reinject-trials/*) ;; *) exit 2;; esac
case "$delay" in 3|4|5|6|7|8|9|10) ;; *) exit 2;; esac
[ "$ppe" = 0 ] || [ "$ppe" = 1 ]
case "${VXLAN_REINJECT_PROFILE:-lan}" in
 lan) verb=inject ;;
 wan) verb=inject_wan ;;
 *) exit 2 ;;
esac
[ "$(cat /tmp/sysinfo/board_name)" = fiberhome,hg5585f-ct ]
probe=/sys/kernel/debug/ppe/vxlan_decap
[ -w "$probe" ]
mkdir -p "$out"
recovery() {
 trap - EXIT HUP INT TERM
 cat "$probe" > "$out/final.txt" 2>&1 || true
 cat /sys/kernel/debug/ppe/vxlan_domains > "$out/domains-final.txt" 2>&1 || true
 dmesg | tail -120 > "$out/dmesg-tail.txt" || true
 sync
 reboot
}
trap recovery EXIT HUP INT TERM
(sleep 45; reboot -f) </dev/null >/dev/null 2>&1 &
sleep "$delay"
# Seed must already have run from the LAN while firewall callbacks are alive.
conntrack -D -s 192.168.99.179 -d 192.168.8.20 -p tcp --dport 51337 > "$out/seed-cleanup.txt" 2>&1 || true
sleep 5
/etc/init.d/firewall stop > "$out/firewall-stop.txt" 2>&1
# GDM4 WAN and WED must close before the independent GDM1/2 gate trial.
ip link set lan1 down
wifi down > "$out/wifi-down.txt" 2>&1
if [ -d /sys/module/mt7915e ]; then
 rmmod mt7915e > "$out/wifi-unload.txt" 2>&1
fi
cat /proc/modules > "$out/modules.txt"
cat "$probe" > "$out/before.txt"
cat /sys/kernel/debug/ppe/vxlan_domains > "$out/domains-before.txt"
printf '%s %s %s\n' "$verb" "$owner" "$ppe" > "$out/request.txt"
dd if="$out/request.txt" of="$probe" bs=128 count=1 2> "$out/write.txt" || true
cat "$probe" > "$out/after.txt"
if grep -q 'quarantine 1' "$out/after.txt"; then
 if grep -q 'submitted 6 failed 0 errors 0 0 0 0 0 0' "$out/after.txt"; then
  echo submitted > "$out/status"
 else
  echo latched-error > "$out/status"
 fi
 # .44's separately timed physical fixtures enter while output is blocked.
 sleep 8
 cat "$probe" > "$out/capture.txt"
else
 echo refused > "$out/status"
fi
