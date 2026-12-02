# IPv4 VXLAN 硬件解封装：原厂调用链与当前接入边界

2026-12-02，继续使用 CCS 共享 REA/Ghidra 服务分析原厂 `hw_nat.ko`、`fe_core.ko`，并在当前 `r43404-e6e43b88e0` 上做受控报文实验。本轮结论：**存在可复用的隧道动作与 CPU/PPE 协作路径，但尚未证实当前 AN7581 可以安全地将任意 IPv4 VXLAN 流直接解封装并硬件转发到 LAN。当前独立扩展仍只启用实验性封装。**

这比“固件里有跳过50字节代码，因此打开DECAP位即可”更具体：已经定位了一条原厂 CPU 剥头、检查 VNI、回注 PPE 的实现，通用 DECAP 位的实际用途，以及当前可见学习条目无法区分 VNI/内层流的现象。没有据此开启未验证的解封装动作。

## 1. 原厂可确认的 CPU/PPE 协作解封装路径

`PpeRxHandler()` 对 CPU reason `0x16` 调用 `PpeHitBindForceToCpuHandler()`。后者按 FOE 的 ACTDP/扩展状态分派；当 ACTDP 在 `0x2d..0x3c` 时选择 `force_to_cpu_handler[6]`。已读回该函数指针表，索引6为 `ecnt_offload_gre_vxlan_wan_offload`（`0x11e8b0`）；索引8是 `ecnt_offload_vxlan_tunnel_offload`（`0x11ebc0`），不能混为一条完全绕过CPU的路径。

`ecnt_offload_gre_vxlan_wan_offload()` 的 IPv4 分支可观察到：

1. 从当前 L3 外层 IPv4 读取协议、分片字段与 VXLAN VNI。
2. 在 `g_vxlan_link` 的20项登记中按 VNI 查找设备，再找到 `DstPort[0xe2..0xf5]` 对应虚拟端口。
3. `skb_pull(skb, 0x24)` 剥除36字节；当前 data 从外层 IPv4 开始，36=IPv4 20+UDP 8+VXLAN 8，内层 Ethernet 头保留。
4. 将 `skb->dev` 指向该 VXLAN 设备，设置内部 magic `0x728d`，调用 `SendToPpe()`。
5. `SendToPpe()` 保存内层 MAC、调整 Ethernet 头并构造携带虚拟端口索引的802.1Q标签，随后调用 `offload_eth_fast_tx_hook(skb, 7)` 回注数据面。

```mermaid
flowchart LR
    WAN["WAN 外层 VXLAN"] --> FE["FE/FOE 命中并送 CPU<br/>reason 0x16"]
    FE --> CPU["CPU 读取 VNI、选择接口<br/>剥除36字节外层 L3/L4/VXLAN"]
    CPU --> INJECT["magic 0x728d<br/>虚拟端口标签回注 PPE"]
    INJECT --> NEXT["后续内层转发路径<br/>仍需与硬件状态关联验收"]
```

这证明原厂至少有 CPU/PPE 协作加速方式。它没有证明每个解封装报文都绕过CPU，也不排除原厂还存在其他硬件路径。已核对分支的检查不等于完整协议校验规范，不能原样复制固定偏移代码作为新后端。

另一条 `FUN_00120af0` 路径会在CPU中读取VNI、返回50字节调整量；反向分支使用外部 hook 和负50字节调整量。这进一步说明固定长度动作与虚拟设备身份需要控制面/CPU协作；它本身不证明硬件对每包VNI都做了隔离检查。

## 2. 通用 DECAP 位与 VXLAN 专用动作是不同机制

`PpeFillInL3Info()` 默认清除解析状态的 DECAP 标志；当 IPv4 输出对应 DS-Lite 表型3，或 IPv6 输出对应6rd表型7时设置该标志。`PpeSetEntryBind()` 再把它写到 FOE IB1 bit23。IPv4 HNAPT表型0/1的VXLAN处理并不会因为识别到UDP4789就沿上述条件设置该位。

VXLAN使用另一套字段：`PpeParseVXLANTunnelInfo()` 写入隧道使能、槽号与四组 hop/action，`PpeSetTunnel_Info()` 将它们编码到 FOE。IPv4 表型中槽号/使能位位于字节偏移0x28，动作位于0x22的高位字段。

| 已观察到的分支 | 原厂行为 | 结论边界 |
| --- | --- | --- |
| 普通动态路径 | 动态槽32–63，解析状态低位动作6，IPv4模板控制字`0x82101245` | 与当前已验证封装实现对应 |
| 内部 magic `0x7298` | 固定槽1（IPv4）或4（IPv6），动作7；IPv4模板`0x80001245`，地址字段交换；强制端口路径调用`PpeSetInfoBlk2(...,4,...)` | 是专用候选机制，未独立确定其所有调用来源、硬件逐包语义和最终输出；不能直接命名为完整硬件解封装 |
| 通用 IB1 bit23 | 上述DS-Lite/6rd条件设置 | 不能仅按`TUNNEL_DECAP`宏名套用到VXLAN |

固定槽共享且初始化只检查其有效位；当前证据也未证明其跨VNI安全回收方式。继续沿用本项目动态槽所有权和失败隔离规则，不占用厂商固定槽来试错。

## 3. 当前实机可见的学习键

已重新核对本机8.20到DUT WAN199.100首跳8.1、.44管理/测试网卡、DUT型号、WAN默认路由与所装版本。实验只发送少量UDP测试报文，没有刷机、改配置、创建VXLAN接口或下发新硬件规则。DUT上没有本轮测试用VXLAN设备，因此这是**当前默认解析配置的学习观察**，不是已启用解封装后的验收。

外层保持 `8.20:55237 → 199.100:4789`，上游NAT后DUT看到源地址199.1。先改变VNI，再保持VNI改变内层端口，分别每组发送200包：

| VNI | 内层UDP源端口 | 可见FOE索引及原始五元组 |
| --- | --- | --- |
| 237 | 41001 | `00c84 UNB 199.1:55237 → 199.100:4789` |
| 238 | 41001 | 同一条目、同一外层元组 |
| 238 | 41003 | 同一条目、同一外层元组 |

重复实验得到相同结果；抓包另外确认两组400个实际发送报文的VNI与内层端口。条目的动作数据保持0，没有新模板或BIND。当前软件 `airoha_ppe_foe_get_entry_hash()` 对IPv4使用原始源/目的IP和端口，当前模板比较也不提供VXLAN VNI匹配接口。

因此现在不能将这条外层UDP条目直接改写成某一条内层连接的转发动作，否则没有已验证的VNI/内层流隔离依据。这里不把相同索引单独当作硅片能力的否定证明：尚未读取全部原始匹配存储，也没有启用或验证其他parser/classifier模式。结论限定为当前可见条目和现有驱动接口不足。

## 4. 98K UDF 能力为何不能直接接通

前次REA证据表明98K有插入/跳过固定50字节的UDF动作。本轮还核对了保留的 `ecnt_hwnat_npu_store_vxlan_hdr()` 完整输出：`GET_HIR(0)==0x0e` 时直接跳过该模板mailbox下发。当前AN7581原厂路径与FE隧道表关联，不能仅凭固件含有UDF代码，就假定当前主机已经配置了该路线。

若改走98K UDF，还需要补齐真实的主机下发协议、UDF与流的绑定、VNI逐包校验/保留、变长IP头与分片/校验和处理、复位回收。它与当前FE封装后端是不同的接入工作。

## 5. 继续实现时的独立补丁接入点

| 接入点 | 必须补齐的内容 |
| --- | --- |
| `airoha_vxlan_impl.h` 的规则接纳 | 明确识别VXLAN ingress，取得外层端点/VNI/虚拟设备身份和内层连接；不能只识别egress是VXLAN。核对netfilter实际输出，不能假设已有TUNNEL_DECAP action |
| PPE RX学习与key关联 | 证明某条RX descriptor/FOE关联哪个VNI和内层流；当前外层UDP五元组不足。若采用回注，验证虚拟端口标签与硬件匹配域的隔离 |
| FE表控制器 | 增加与写入同锁串行的读回路径，核对五组SRAM、动作7及超时；先验证动作，不先创建对LAN的直接硬件转发 |
| RX到LAN/DSA输出 | 校验目的接口、MAC、TTL/ECN、校验和、fragment/MTU边界；保留外层身份或在硬件中验证，不能剥头后丢失VNI校验依据 |
| 生命周期 | FDB/邻居/路由/接口变化和复位时，先撤销全部关联FOE再回收模板；回注/部分卸载单独计数 |

原厂 `fe_dump_tunnel_table()` 已给出精确读回协议：FE偏移0x207c写`(slot<<8)|(bank<<16)|0x01`，等待bit31置位；bank4的控制字读0x2080，bank0–3分别按0x208c、0x2088、0x2084、0x2080读四个word。写入命令使用0x11。即使读回也会操作共享控制器，必须与现有表写入同锁，不在实机用未串行的devmem命令试验。

建议先完成表读回和带身份的RX观察，再区分两项交付：CPU保留VNI校验并回注PPE的协作加速，以及真正绕过CPU的硬件解封装。后者至少要通过相同外层五元组/相同内层元组/不同VNI的隔离负例。只有封装已实机通过，不能把反向896Mbps解释成解封装已卸载。

实现继续限于新增overlay文件和独立992补丁，不修改上游VXLAN核心或原有补丁。当前没有新增解封装代码或开启相关寄存器。

## 6. 证据与限制

本轮使用共享CCS REA MCP，经SSH-MCP访问已配置的HTTP服务，Ghidra12.1.4；复用已上传样本，核对本地、CCS及容器哈希。未在本机运行反汇编。样本：

- `hw_nat.ko`：`89c0abc88f666a3fdae5eb467d855a1b92396bb6a9907fd69fe9dbb4e175dc53`
- `fe_core.ko`：`4312c066abf1d565f7104f96bb4c146bf2200203cef48ab77a62448ea310ae1c`

| 范围 | REA Evidence ID |
| --- | --- |
| RX、TX、规则填充调用链 | `ev_c72c125b7747d23dd1e0562a74fb98cd598bc4e3d106ed7e9f6b4f3b36e4faec` |
| force-to-CPU选择与内层字段 | `ev_b64b89781c43302eff0e4443b1a6e20dbca383dc5ae24f9a9a160a40e2a6d841` |
| 函数指针表原始读取 | `ev_2adab425c8c871efe16fa1e9d6e97b7a1abe24c0f63b96c4b696856bbf96ce8c` |
| 明确VNI检查、36字节剥头与回注 | `ev_90b95597a6b23515d8bf6ae5c64138d34cc74e24f2d1accfb5edd850cee8818f` |
| SendToPpe虚拟端口注入 | `ev_bd13899ef4c0b9eb0e8105f6701a093adf5d64dbbbd8c31e206d1595999f35b3` |
| 50字节调整量与CPU辅助路径 | `ev_562d5fb5a92742c7a1ff236cd444814177743a094da1eafd9860549f82b2d947` |
| bit23最终绑定、保存/恢复接口 | `ev_4a7bcd72a8d28cc16f852f15cb6e9483e172c55f678ab781c2ace96854641f1b` |
| DS-Lite/6rd条件与IPv4解析 | `ev_01f84def3783181290356ccf0784efc3c34ff588c77bba54d661c350d4685fa8` |
| FE写入与五组读回 | `ev_a844c797a7a67814152791e8af4903319ed839a0ce60c2516920634101dc1f44` |
| HIR0x0e跳过NPU模板（保留证据） | `ev_2fb8dc670500038ac5b6349b57b2ec6265097f3822c0155153ce0da4417ef5f1` |

静态伪代码是反编译观察，不是硬件执行证据。已保存26条本轮完整REA记录及逐次MCP响应；向只读样本目录导出汇总包失败，因此不宣称生成了该汇总文件。一个猜测的函数名`PpeExtIfHandler`未解析，其余本报告引用的函数均返回成功；未知项不作为结论依据。

CCS与本地原始输出：`output/vxlan-decap-20261202/`，包含REA结果、Evidence索引、伪代码、pcap和设备快照。没有保留活动分析会话或测试进程，没有新增测试接口/防火墙规则；30项配置哈希一致，测试后Web表单/概览HTTP200，WAN carrier/default route正常，.44经99.1外网ping2/2成功。
