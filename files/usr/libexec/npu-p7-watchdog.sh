#!/bin/sh
# 98K NPU PSE Port 7 (CDM4) 队列监控取证与 TDMA1 死锁自愈看门狗

STATE_FILE="/tmp/npu-p7-watch.state"
WATCH_LOG="/tmp/npu-p7-watch.log"
ANOMALY_LOG="/etc/npu-p7-anomaly.log"
CRASH_LOG="/etc/npu-p7-crash.log"
LAST_REBOOT_FILE="/etc/npu-p7-last-reboot"
NPU_RX_DBG="/sys/kernel/debug/ieee80211/phy0/mt76/npu_rx"

# 按字节或行数上限裁剪日志，避免写爆 /tmp 或闪存
trim_log_bytes() {
    local file="$1" max_bytes="$2" keep_lines="$3" size
    [ -f "$file" ] || return 0
    size=$(wc -c < "$file" 2>/dev/null || echo 0)
    if [ "${size:-0}" -gt "$max_bytes" ]; then
        tail -n "$keep_lines" "$file" > "${file}.tmp" 2>/dev/null && mv "${file}.tmp" "$file"
    fi
}

trim_log_lines() {
    local file="$1" max_lines="$2" keep_lines="$3" lines
    [ -f "$file" ] || return 0
    lines=$(wc -l < "$file" 2>/dev/null || echo 0)
    if [ "${lines:-0}" -gt "$max_lines" ]; then
        tail -n "$keep_lines" "$file" > "${file}.tmp" 2>/dev/null && mv "${file}.tmp" "$file"
    fi
}

# 读取 TDMA1 当前硬件指针 (DTX) 对应的 32 字节描述符与 npu-pkt 载荷前 32 字节
dump_tdma1_dtx() {
    local idx="$1" desc_addr w0 w1 w2 w3 w4 w5 w6 w7 pkt_addr off line=""
    idx=$((idx & 1023))
    desc_addr=$((0x1e809780 + idx * 32))
    w0=$(devmem "$desc_addr" 32 2>/dev/null)
    w1=$(devmem "$((desc_addr + 4))" 32 2>/dev/null)
    w2=$(devmem "$((desc_addr + 8))" 32 2>/dev/null)
    w3=$(devmem "$((desc_addr + 12))" 32 2>/dev/null)
    w4=$(devmem "$((desc_addr + 16))" 32 2>/dev/null)
    w5=$(devmem "$((desc_addr + 20))" 32 2>/dev/null)
    w6=$(devmem "$((desc_addr + 24))" 32 2>/dev/null)
    w7=$(devmem "$((desc_addr + 28))" 32 2>/dev/null)
    printf "tdma1_desc[%d/0x%03x]@0x%08x: %s %s %s %s | %s %s %s %s\n" \
        "$idx" "$idx" "$desc_addr" "$w0" "$w1" "$w2" "$w3" "$w4" "$w5" "$w6" "$w7"

    case "$w2" in
        0x94*|0X94*)
            pkt_addr=$(( $(($w2)) & ~3 ))
            for off in 0 4 8 12 16 20 24 28; do
                line="${line} $(devmem "$((pkt_addr + off))" 32 2>/dev/null)"
            done
            printf "pkt_head@0x%08x:%s\n" "$pkt_addr" "$line"
            ;;
    esac
}

# 前置守卫：仅当 devmem 可用且 98K NPU RX 处于运行态时执行巡检
command -v devmem >/dev/null 2>&1 || exit 0
[ -r "$NPU_RX_DBG" ] && grep -q '^started: 1' "$NPU_RX_DBG" 2>/dev/null || exit 0

p7_raw=$(devmem 0x1fb5016c 32 2>/dev/null) || exit 0
p7_val=$(($p7_raw))
iq=$(( (p7_val >> 16) & 65535 ))
oq=$(( p7_val & 65535 ))
drops=$(($(devmem 0x1fb5013c 32 2>/dev/null || echo 0)))
pse_pool=$(devmem 0x1fb50108 32 2>/dev/null)
pse_buf=$(devmem 0x1fb50104 32 2>/dev/null)
ctx=$(($(devmem 0x1fb50818 32 2>/dev/null || echo 0)))
dtx=$(($(devmem 0x1fb5081c 32 2>/dev/null || echo 0)))
glo=$(devmem 0x1fb50a04 32 2>/dev/null)
phy1_rx=$(cat /sys/class/net/phy1-ap0/statistics/rx_packets 2>/dev/null || echo 0)
sta_cnt=$(iw dev phy1-ap0 station dump 2>/dev/null | grep -c '^Station' || echo 0)

ts=$(date "+%Y-%m-%d %H:%M:%S")
minute=$(date "+%M")

has_prev=0
last_iq=-1
last_dtx=-1
last_drops=-1
strikes=0
if [ -r "$STATE_FILE" ]; then
    read -r last_iq last_dtx last_drops strikes < "$STATE_FILE" 2>/dev/null || true
    [ -n "$last_iq" ] && has_prev=1
fi
[ -n "$strikes" ] || strikes=0

# 1. /tmp 滚动监测日志：首次采样、IQ 发生变化、IQ > 2 偏高或整点心跳时记录
if [ "$has_prev" -eq 0 ] || [ "$iq" -ne "$last_iq" ] || [ "$iq" -gt 2 ] || [ "$minute" = "00" ]; then
    printf "%s iq=%d oq=%d pse_pool=%s pse_buf=%s drops=%d ctx=0x%x dtx=0x%x glo=%s phy1_rx=%s sta=%s\n" \
        "$ts" "$iq" "$oq" "$pse_pool" "$pse_buf" "$drops" "$ctx" "$dtx" "$glo" "$phy1_rx" "$sta_cnt" >> "$WATCH_LOG"
    trim_log_lines "$WATCH_LOG" 200 150
fi

# 2. 异常跃升持久化取证：当 IQ >= 16 且相对上次发生变化时落盘留证（限制 <= 32KB）
if [ "$iq" -ge 16 ] && [ "$iq" -ne "$last_iq" ]; then
    {
        printf "=== ANOMALY %s ===\n" "$ts"
        printf "iq=%d oq=%d pse_pool=%s pse_buf=%s drops=%d ctx=0x%x dtx=0x%x glo=%s phy1_rx=%s sta=%s\n" \
            "$iq" "$oq" "$pse_pool" "$pse_buf" "$drops" "$ctx" "$dtx" "$glo" "$phy1_rx" "$sta_cnt"
        dump_tdma1_dtx "$dtx"
    } >> "$ANOMALY_LOG"
    trim_log_bytes "$ANOMALY_LOG" 32768 120
fi

# 3. 死锁判定：P7 IQ >= 120 且 TDMA1 收发未对齐且 DTX 与回送计数连续停滞
if [ "$has_prev" -eq 1 ] && [ "$iq" -ge 120 ] && [ "$ctx" -ne "$dtx" ] && [ "$dtx" -eq "$last_dtx" ] && [ "$drops" -eq "$last_drops" ]; then
    strikes=$((strikes + 1))
else
    strikes=0
fi

printf "%d %d %d %d\n" "$iq" "$dtx" "$drops" "$strikes" > "${STATE_FILE}.tmp" && mv "${STATE_FILE}.tmp" "$STATE_FILE"

# 4. 连续两次命中（约 2 分钟确认彻底死锁）：先全量取证落盘，再按防循环护栏执行自愈重启
if [ "$strikes" -ge 2 ]; then
    up_sec=$(awk '{print int($1)}' /proc/uptime 2>/dev/null || echo 0)
    now_sec=$(date +%s)
    last_reboot=0
    [ -r "$LAST_REBOOT_FILE" ] && read -r last_reboot < "$LAST_REBOOT_FILE" 2>/dev/null || true
    since_reboot=$((now_sec - ${last_reboot:-0}))

    {
        printf "=== DEADLOCK SNAPSHOT %s (uptime=%ss strikes=%d) ===\n" "$ts" "$up_sec" "$strikes"
        printf "iq=%d oq=%d pse_pool=%s pse_buf=%s drops=%d ctx=0x%x dtx=0x%x glo=%s phy1_rx=%s sta=%s\n" \
            "$iq" "$oq" "$pse_pool" "$pse_buf" "$drops" "$ctx" "$dtx" "$glo" "$phy1_rx" "$sta_cnt"
        dump_tdma1_dtx "$dtx"
        echo "--- npu_rx ---"
        cat "$NPU_RX_DBG" 2>/dev/null
        echo "--- station dump ---"
        iw dev phy1-ap0 station dump 2>/dev/null | grep -E "Station|inactive time|rx packets|tx packets|tx retries|tx bitrate|signal avg"
        echo "--- recent logread ---"
        logread 2>/dev/null | grep -vE "dropbear\[|Binding to interface" | tail -n 20
    } >> "$CRASH_LOG"
    trim_log_bytes "$CRASH_LOG" 65536 240

    if [ "$up_sec" -ge 300 ] && [ "$since_reboot" -ge 3600 ]; then
        echo "$now_sec" > "$LAST_REBOOT_FILE"
        logger -t npu-p7-watchdog -p daemon.err "PSE P7 deadlock detected (iq=$iq ctx=$ctx dtx=$dtx), snapshot saved, rebooting to recover 5GHz"
        sync
        reboot
    else
        echo "SKIP REBOOT guard: up_sec=${up_sec}s since_last_reboot=${since_reboot}s" >> "$CRASH_LOG"
        logger -t npu-p7-watchdog -p daemon.warn "PSE P7 deadlock detected (iq=$iq), reboot suppressed by anti-loop guard"
    fi
fi

exit 0
