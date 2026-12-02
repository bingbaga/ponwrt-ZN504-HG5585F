# IPv4 VXLAN 硬件封装与解封装能力边界

本轮结论：**封装已有实机模板编程和关联 FOE BIND 证据；解封装有原厂实现和固件动作线索，但当前独立扩展仍未实现或验收硬件解封装。** 不能仅设置一个 DECAP 位，就宣称双向卸载。

## 三层证据

| 层次 | 已知事实 | 不能由此推导的结论 |
| --- | --- | --- |
| 当前 PonWrt 扩展 | 为静态 IPv4 VXLAN 编程 FE 五组模板，关联内层 IPv4 TCP/UDP FOE 的隧道使能和槽号 | 反向 TCP 高速率、conntrack 的 HW_OFFLOAD 标记不等于解封装卸载 |
| 原厂主机模块 | `PpeParseVXLANTunnelInfo` 有动态槽与 `0x7298` 固定槽分支；`FUN_00142240` 的两个参数分支产生不同控制字，并在 IPv4 分支交换地址字段 | 未还原包类型枚举/完整 RX 键前，不能把分支值直接当作公开硬件 API |
| 保留的 98K 固件 | 前次 REA 已定位固定 50 字节插入及跳过动作；存在执行移除外层头的能力线索 | 固定跳过 50 字节不自动验证 VXLAN flags、VNI、IP options、UDP/IP 校验和和租户隔离 |

当前 Airoha 头文件虽定义 `AIROHA_FOE_IB1_BIND_TUNNEL_DECAP`，通用隧道位也用于其他封装类型，不能凭名字确认 VXLAN 接纳方式。当前 RX 学习只在 `PPE_CPU_REASON_HIT_UNBIND_RATE_REACHED` 时进入 PPE 匹配；实验室 WAN 的可见 UDP FOE 是外层 `192.168.199.1:4789 → 192.168.199.100:4789`，而软件解封装后的连接使用内层地址。必须解决两者的键关联，不能用内层五元组盲目绑定该外层条目。

## 解封装仍需补齐的接口

1. 确认 FE 对 VXLAN ingress 的识别配置、descriptor reason、实际 UNBIND/FOE 布局，以及硬件匹配是否包含外层源/目的地址、UDP 端口与 VNI。两个不同 VNI 使用相同内层五元组必须隔离；仅有一个外层 UDP 五元组也不足以区分同一 VTEP 间的不同内层连接。
2. 将软件 flowtable 的 VXLAN ingress 身份映射到可证明隔离的硬件 key，同时校验本机 VTEP、VNI 与目的 MAC。支持掩码范围必须明确，其他配置保持软件路径。
3. 确认 FE 原生解封装与 98K UDF 跳过路径各自适用的 SoC/报文表示。对当前 AN7581 优先沿已验证的 FE/FOE 接入点研究，不直接移植另一 SoC 的 mailbox 模板。
4. 实现 RX checksum/ECN/TTL/DF/fragment/MTU 的软件等价行为，以及面向 LAN/DSA 的输出动作、计数、邻居/FDB/路由失效和模板生命周期。
5. 以 SRAM 读回、匹配 FOE BIND、双端抓包、CPU 解封装路径计数和对端接收量关联验收；覆盖畸形报文、VNI 重叠和状态迁移。通过前继续默认关闭。

因此可以继续做硬件解封装后端，但它是独立的数据面接入工作；目前不能直接启用，也不能保证现有 FE lookup 格式已满足全部隔离要求。当前声明保持“实验性 IPv4 封装”，反向数据仍按软件解封装解释。

## 分析来源

本轮复用先前保留的 CCS REA 输出及当前 Linux 6.18.60 Airoha 源码；没有声称重新运行或新增了 REA 反编译。原厂 `hw_nat.ko` SHA-256：`89c0abc88f666a3fdae5eb467d855a1b92396bb6a9907fd69fe9dbb4e175dc53`。

| 保留的 REA 结果 | Evidence ID |
| --- | --- |
| VXLAN 解析与动态/固定槽分支 | `ev_c2e5d7f325bd84a2ef50c674032d1317d5e7864a7734775b81a6ed97e44c6cfd` |
| 两种表项构造分支 | `ev_7e0bc69eb7f394e3c77f82015b43100c8129eafd067f1eb0b3bb71416e957b7c` |
| CPU reason 0x16 识别 | `ev_5134ac3ed40566ffdbef41d281f56bd20af8fa94b426919d25aa3df03a042a29` |
| 原厂快速处理与接口交接 | `ev_e957ef608baf68f6c8ab1ea764b2fd48ee70da500aa95f9f73464705f43d57d3` |

固件动作的前次证据及样本摘要见 [原厂分析](an7581-stock-vxlan-offload.md)。这些是静态实现线索，与本轮当前固件的运行验证分开陈述。
