#!/bin/sh
# PonWrt (Airoha AN7581) 单一网络调优配置源 (支持全量模式与 `netdev <dev>` 轻量热插拔模式)

tune_netdev() {
    local dev="$1" q idx mask eth_port
    [ -n "$dev" ] && [ -d "/sys/class/net/$dev" ] || return 0

    case "$dev" in
        eth0|pon0|lan1)
            # 有线/PON 接收队列轮转分配至 CPU1/2/3，将 CPU0 完整留给硬件锁定 CPU0 的 mt7915e Wi-Fi
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -d "$q" ] || continue
                idx="${q##*-}"
                case $((idx % 3)) in
                    0) mask=e ;; # CPU1
                    1) mask=e ;; # CPU2
                    2) mask=e ;; # CPU3
                esac
                [ -f "$q/rps_cpus" ] && echo "$mask" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 512 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set "$dev" txqueuelen 5000 2>/dev/null || true
            [ -w "/sys/devices/virtual/net/br-lan/brif/$dev/multicast_router" ] && \
                echo 2 > "/sys/devices/virtual/net/br-lan/brif/$dev/multicast_router" 2>/dev/null || true
            ;;
        lan2|lan3|lan4)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "0" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 0 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set "$dev" txqueuelen 5000 2>/dev/null || true
            [ -w "/sys/devices/virtual/net/br-lan/brif/$dev/multicast_router" ] && \
                echo 2 > "/sys/devices/virtual/net/br-lan/brif/$dev/multicast_router" 2>/dev/null || true
            ;;
        phy0-ap0|phy1-ap0)
            # 关闭无线口软件 RPS 跨核开销，保持 mt7915e 收发与 CPU0 硬件中断的本地缓存亲和性
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "0" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 0 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set "$dev" txqueuelen 1000 2>/dev/null || true
            ;;
        pppoe-wan)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "6" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 2048 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set "$dev" txqueuelen 5000 2>/dev/null || true
            ;;
        dae0)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "6" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 2048 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set "$dev" txqueuelen 1000 2>/dev/null || true
            ;;
        pon0.*)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "0" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 0 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set "$dev" txqueuelen 5000 2>/dev/null || true
            ;;
        br-lan)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "0" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 0 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ip link set br-lan txqueuelen 5000 2>/dev/null || true
            echo 0x4000 > /sys/devices/virtual/net/br-lan/bridge/group_fwd_mask 2>/dev/null || true
            echo 1 > /sys/devices/virtual/net/br-lan/bridge/multicast_snooping 2>/dev/null || true
            echo 1 > /sys/devices/virtual/net/br-lan/bridge/multicast_querier 2>/dev/null || true
            for eth_port in /sys/devices/virtual/net/br-lan/brif/lan* /sys/devices/virtual/net/br-lan/brif/eth*; do
                [ -w "$eth_port/multicast_router" ] && echo 2 > "$eth_port/multicast_router" 2>/dev/null || true
            done
            ;;
        br-iptv)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "0" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 0 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ;;
        tailscale0)
            for q in /sys/class/net/"$dev"/queues/rx-*; do
                [ -f "$q/rps_cpus" ] && echo "0" > "$q/rps_cpus" 2>/dev/null || true
                [ -f "$q/rps_flow_cnt" ] && echo 0 > "$q/rps_flow_cnt" 2>/dev/null || true
            done
            ethtool -K tailscale0 rx-udp-gro-forwarding on rx-gro-list off 2>/dev/null || true
            ;;
    esac
}

if [ "$1" = "netdev" ] && [ -n "$2" ]; then
    sysctl -w net.core.rps_sock_flow_entries=16384 >/dev/null 2>&1 || true
    tune_netdev "$2"
    exit 0
fi

# 1. 硬中断分核：有线/PON 中断迁至 CPU1/2/3，将 CPU0 专职腾给硬件固定 CPU0 的 mt7915e 无线
pin_irq() {
    local irq_num
    irq_num=$(awk -v name="$1" '$NF == name { gsub(":", "", $1); print $1; exit }' /proc/interrupts)
    [ -n "$irq_num" ] && [ -w "/proc/irq/$irq_num/smp_affinity_list" ] && \
        echo "$2" > "/proc/irq/$irq_num/smp_affinity_list" 2>/dev/null || true
}
pin_irq "airoha_eth.0" 1
pin_irq "airoha_eth.4" 2
pin_irq "1fb64000.ethernet" 3
pin_irq "airoha-xpon-phy" 3

# 2. 释放 Wi-Fi NAPI 与 mt76-tx 线程默认亲和性 (0-3)，避免与 CPU0 无线硬中断跨核割裂
for p in /proc/[0-9]*/status; do
    [ -r "$p" ] || continue
    pid="${p#/proc/}"
    pid="${pid%/status}"
    name=$(awk '/^Name:/{print $2}' "$p" 2>/dev/null)
    case "$name" in
        napi/phy*|mt76-tx*)
            taskset -p -c 0-3 "$pid" >/dev/null 2>&1 || true
            ;;
    esac
done

# 3. 加载统一 sysctl 并执行全部现存网卡参数调优
sysctl -p /etc/sysctl.d/99-ponwrt-optimized.conf >/dev/null 2>&1 || true
sysctl -w net.core.rps_sock_flow_entries=16384 >/dev/null 2>&1 || true
for d in /sys/class/net/*; do
    tune_netdev "$(basename "$d")"
done

# 4. CPU performance、光猫进程 OOM 免疫及 cgroup 内存护栏
for g in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    [ -w "$g" ] && echo performance > "$g" 2>/dev/null || true
done
for p in $(pgrep airoha-pond 2>/dev/null); do
    echo -1000 > "/proc/$p/oom_score_adj" 2>/dev/null || true
done
if [ -d /sys/fs/cgroup/services/tailscale ]; then
    echo 67108864 > /sys/fs/cgroup/services/tailscale/memory.high 2>/dev/null || true
    echo 100663296 > /sys/fs/cgroup/services/tailscale/memory.max 2>/dev/null || true
fi
if [ -d /sys/fs/cgroup/services/honk ]; then
    echo 134217728 > /sys/fs/cgroup/services/honk/memory.high 2>/dev/null || true
    echo 167772160 > /sys/fs/cgroup/services/honk/memory.max 2>/dev/null || true
fi
tailscale set --accept-routes=false 2>/dev/null || true
exit 0
