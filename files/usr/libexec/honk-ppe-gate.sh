#!/bin/sh
# Honk (eBPF) 与 Airoha AN7581 硬件 PPE 共存精确门控脚本 (唯一 bind_rate 管理源)
MODE="${1:-sync}"
FLAG_FILE="/var/run/honk-ppe-gate"
if [ "$MODE" = "sync" ]; then
    if pidof honk-core >/dev/null 2>&1; then
        MODE="enable"
    else
        MODE="disable"
    fi
fi
if [ "$MODE" = "enable" ]; then
    touch "$FLAG_FILE"
else
    rm -f "$FLAG_FILE"
fi
if [ -w /sys/kernel/debug/ppe/bind_rate ]; then
    echo "10 10" > /sys/kernel/debug/ppe/bind_rate 2>/dev/null || true
fi
nft list chain inet fw4 offload_ft >/dev/null 2>&1 || exit 0
if [ "$MODE" = "enable" ]; then
    nft -f - <<'NFT'
flush chain inet fw4 offload_ft
add rule inet fw4 offload_ft meta l4proto != { tcp, udp } return
add rule inet fw4 offload_ft ct state != established return
add rule inet fw4 offload_ft meta l4proto { tcp, udp } th dport { 53, 853 } return
add rule inet fw4 offload_ft meta l4proto { tcp, udp } th sport { 53, 853 } return
add rule inet fw4 offload_ft meta mark & 0xc8000000 != 0x40000000 return
add rule inet fw4 offload_ft counter comment "honk-ppe-offload-hits"
add rule inet fw4 offload_ft flow add @ft comment "honk-ppe-gate"
NFT
else
    nft -f - <<'NFT'
flush chain inet fw4 offload_ft
add rule inet fw4 offload_ft meta l4proto != { tcp, udp } return
add rule inet fw4 offload_ft ct state != established return
add rule inet fw4 offload_ft meta l4proto { tcp, udp } th dport { 53, 853 } return
add rule inet fw4 offload_ft meta l4proto { tcp, udp } th sport { 53, 853 } return
add rule inet fw4 offload_ft counter comment "default-ppe-offload-hits"
add rule inet fw4 offload_ft flow add @ft comment "default-ppe-gate"
NFT
fi
