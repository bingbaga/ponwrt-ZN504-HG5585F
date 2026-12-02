#!/bin/sh
# Runs ON the lab DUT. Configuration is untouched. Each successful arm latches
# all QDMA RX drops until reboot; never depend on remote SSH after arming.
set -eu
[ "$#" -eq 6 ] || { echo 'usage: trial RESULT_DIR DELAY IFINDEX SRC_HEX DST_HEX VNI' >&2; exit 2; }
out=$1
delay=$2
ifindex=$3
src=$4
dst=$5
vni=$6
case "$out" in /root/vxlan-decap-trials/*) ;; *) exit 2;; esac
[ "$delay" -ge 3 ] && [ "$delay" -le 60 ]
[ "$(cat /tmp/sysinfo/board_name)" = 'fiberhome,hg5585f-ct' ]
probe=/sys/kernel/debug/ppe/vxlan_decap
[ -w "$probe" ]
mkdir -p "$out"
# Persistent results contain descriptors, not configuration backups or secrets.
recovery() {
 trap - EXIT HUP INT TERM
 cat "$probe" > "$out/final.txt" 2>&1 || true
 [ ! -r /sys/kernel/tracing/trace ] || cat /sys/kernel/tracing/trace > "$out/trace.txt"
 dmesg | tail -100 > "$out/dmesg-tail.txt" || true
 sync
 reboot
}
trap recovery EXIT HUP INT TERM
# Independent timeout survives this script failing during the blocked RX window.
(sleep 45; sync; reboot -f) </dev/null >/dev/null 2>&1 &
sleep "$delay"
cat "$probe" > "$out/before.txt"
cat /sys/kernel/debug/ppe/vxlan_tables > "$out/tables-before.txt"
printf 'arm %s %s %s %s 0\n' "$ifindex" "$src" "$dst" "$vni" > "$out/request.txt"
# One write syscall: shell printf implementations may split or retry writes.
dd if="$out/request.txt" of="$probe" bs=128 count=1 2> "$out/arm-error.txt" || true
cat "$probe" > "$out/after-arm.txt"
if grep -q 'quarantine 1' "$out/after-arm.txt"; then
 echo armed > "$out/arm-status"
else
 echo refused > "$out/arm-status"; exit 1
fi
sleep 3
cat "$probe" > "$out/capture.txt"
printf 'stop\n' > "$probe" || true
cat /sys/kernel/debug/ppe/vxlan_tables > "$out/tables-after.txt"
