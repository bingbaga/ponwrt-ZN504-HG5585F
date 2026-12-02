# VXLAN DSA 改造与实机验证

2026-12-02，已实现上轮定位出的 DSA 入端口和 RX 表示问题，并在 HG5585F CT 上验证规则接纳、FE 编程完成、对应隧道 FOE BIND、对端接收及失效回收。当前设备运行 `r43395-69c8bef58b`。这是静态 IPv4 单播封装路径的实验验证；解封装仍走软件，没有扩展为完整双向硬件卸载。

## 改造内容

实现继续保存在新 overlay 文件与独立 `992-net-airoha-add-opt-in-vxlan-encapsulation.patch`，不直接改动上游驱动、原有补丁或 98K 固件。

- 入端口保存逻辑用户 ifindex、实际 conduit ifindex 和 DSA port 三项身份。解析 `lan4` 到 Airoha `eth0/GDM`，核对设备 namespace、GDM 所有权、switch index 0、MTK tag 协议和 CPU 端口归属，拒绝 LAG、级联交换机和不支持的 VLAN 路径。
- RX 使用 FE 已经生成的 `METADATA_HW_PORT_MUX`。除了端口号，还验证 metadata 是当前 GDM 为该端口持有的原对象，避免错误设备或缺失元数据仅凭 ifindex 通过。
- FE 已剥离 MTK tag，实际 L3 从 skb 当前 data 开始；代码从原以太网头核对 IPv4 类型，允许预期的 `ETH_P_XDSA` 表示，不插入或删除 skb 字节。
- 校验 IPv4 长度、四元组、协议、分片和选项；审查中发现只读取 24 字节不足以检查完整 TCP/UDP 最小头，已补失败测试并改为按协议读取 40/28 字节，校验 TCP data offset 与 UDP length。
- 新增只读 `/sys/kernel/debug/ppe/vxlan`，记录规则、入口/路由拒绝、模板、RX 匹配、MMIO 和绑定失败计数，显示资源槽与隔离状态。

## 验证证据

最终镜像来自 CCS `output/69c8bef58b40.rY6bLoVr/`，构建退出码 0，8 核、无 CPU quota，沿用持久工具链、下载与 ccache。镜像大小 45,879,604 字节，SHA-256：

```text
196a8fffa37c3d0bfc42b3d472877e3a9eb600e9c8f72885888c29c7059320c9
```

刷入前已导出配置到 .44、核对 CT 型号、镜像校验和与 `sysupgrade -T`。使用保留配置的 `sysupgrade <image>`，未使用 `-n`。最终 30 项配置哈希全部与本轮改造前一致。

测试路径仍为 `.44/192.168.99.179 → 99.1 → WAN 192.168.199.100 → RouterOS → 本机 192.168.8.20`。外层 UDP 4789/VNI 237，隧道地址 `198.18.237.1/30 ↔ 198.18.237.2/30`，MTU 1450。独立测试 flowtable 包含 `lan4`、`lan1`、`vx237`。

流量运行期间捕获到：

```text
rules: 2
reject_rule: 0
reject_ingress: 0
retry_rtnl: 0
reject_route: 0
templates: 2
write_errors: 0
rx_match: 1
rx_reject: 0
bind_errors: 0
slot 32 refs 2 quarantined 0

01188 BND IPv4 5T
orig=192.168.99.179:37069->198.18.237.2:5237
data=007f0060
```

`data` 低 7 位 `0x60` 为隧道使能位 `0x40` 加槽 32。相同流的 conntrack 显示 `[HW_OFFLOAD]`。UDP 测试也观察到相同槽的 BIND 条目（`ib1=610001d8`，UDP 位已设置）。对端抓包确认外层地址/VNI 和该内层流，对端 iperf 完成收包。这里的证据比上一版仅有软件吞吐多出了模板编程和对应 FOE 的硬件 BIND。

| 最终镜像上的短时测试 | 接收结果 |
| --- | --- |
| TCP 正向，20 秒 | 714.44 Mbps |
| TCP 反向，8 秒 | 890.12 Mbps |
| UDP 正向，100 Mbps/12 秒/1200 字节 | 99.99 Mbps，125,002 包，零丢包 |
| 转发期间更新同一目标邻居 | 原有槽引用及 BIND 被撤销，TCP 继续完成，711.76 Mbps |

这些速率是整次连接的结果，可能包含硬件命中、软件 flowtable 和失效后的软件转发阶段；不能据此宣称整段流量都在硬件完成，或反向解封装已卸载。当前保守 notifier 会在网络事件时撤销相关实验状态，长时间性能还需要单独评估。尚未独立读回全部五组 FE SRAM 数据，模板编程依据成功的完成 ACK、资源状态和关联 FOE 观察。

## 回收与不支持配置

邻居更新前，槽 32 有两个引用且对应流为 BIND；更新后立即出现 `blocked: 1`，该槽引用和对应 BIND 均消失，之后 admission 恢复。未出现 MMIO/绑定错误或被隔离的槽。

额外把测试接口切为 `learning` 后，驱动按能力边界拒绝该配置，`reject_route` 增长，未增加硬件模板。但这个负例的端到端吞吐没有通过：软件 FDB 学到了对端 MAC 对应 `192.168.199.1` 而不是配置的 `192.168.8.20`，随后连接超时。关闭 learning 并删除该动态 FDB 后，双方 ping 立即恢复。本轮只将“能力拒绝生效”作为通过项；不将该负例描述为无损软件回退，也不凭此单独断定上游 NAT 的具体规则。该异常只存在于临时测试接口，清理时一并删除。

测试结束已删除两端 `vx237`、临时主机路由、独立 flowtable、实验防火墙规则和专用 iperf 服务，没有保留临时 permanent 邻居。最终 LuCI 登录后管理概览 HTTP 200，WAN GPY211C/carrier/default route 正常，双频 AP 启用，.44 经 PonWrt 访问外网正常。

## 自动检查及边界

`tests/vxlan/run.sh` 通过 ASan/UBSan 检查生产 helper，覆盖原 lan4/conduit 身份、错误端口、错误 conduit、外来/缺失 metadata、VLAN、不支持协议和畸形 TCP/UDP/IP 头。原格式/槽位生命周期用例保持通过，Python 构建配置与设备清单测试 2/2 通过。5 个 overlay 头文件 checkpatch 均为 0 errors/0 warnings。已通过独立最终代码审查并处理其 TCP/UDP 长度发现。

不同 DSA 物理口和不同 VNI 重叠内层地址的实机隔离、全表 SRAM 读回、长期转发比例、IPv6 外层及硬件解封装仍未验收。实现保留实验开关默认关闭的常规构建行为；本次安装的 lab 镜像通过 boot argument 开启该开关。

本地镜像/构建记录：`output/hg5585f-ct-vxlan-dsa-69c8bef58b/`。实机 JSON、BIND 快照、回收前后状态与外层抓包：`output/vxlan-dsa-validation/`。这些运行产物不提交 Git。
