# IPv4 VXLAN 硬件解封装：原厂调用链与当前接入边界

2026-12-02至03，使用 CCS 共享 REA/Ghidra 服务追踪原厂模块，并实现独立实验驱动、编译保留配置刷机验证。**已在AN7581实机确认action7硬件剥除50字节VXLAN外层并送CPU；相同外层五元组的VNI238也命中VNI237模板，隔离负例失败，因此禁止自动硬件解封装转发到LAN。** 新代码保留默认关闭的实验入口，并明确拒绝VXLAN ingress/ENC规则自动卸载，保持Linux软件解封装。最新实测见第9节；前文保留各阶段的证据边界。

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

## 7. 继续追踪后的编码准备度

本节是同日后续分析，基线仍为 `f5bc12ba83`。**现在足以编写默认关闭、只捕获和丢弃实验流量的 action7 验证后端；尚不足以启用对 LAN 的通用硬件解封装转发。** 下一步需要用代码验证硬件的逐包行为，而不是继续仅搜索固件中的功能名称。具体接口、字段、实验阶段和停止条件见[实现计划](superpowers/plans/2026-12-02-vxlan-decap-readiness.md)。这不代表解封装代码已实现或实机已通过。

### 7.1 新确认的 QDMA 接收协议

在原厂 `qdma_lan.ko` 的 `qdma_bm_receive_packets()` 中，`GET_HIR()==0x0e` 分支在普通 Ethernet RX callback 前执行：

```text
marker = (rx_msg0 >> 14) & 0xffff
virtual_if = (rx_msg2 >> 24) & 0xff
ra_sw_nat_hook_tunnel_down_acc_hook(skb, packet_len,
                                  marker, virtual_if,
                                  0x7275, &rx_msg1, 4)
```

`ecnt_hwnat_entry_init()` 在同一 HIR 条件下把该 hook 设置为 `PpeExtIfTUNNELDOWNHandler()`。后者接受 `0x7297..0x7299`；VXLAN 对应虚拟接口范围 `0xe2..0xf5`，按 `DstPort[virtual_if]` 恢复设备，调用 `PpeRxinfoHandler()`、`eth_type_trans()` 和 `netif_rx()`。匹配的有效接口必须处于 UP；其处理分支对无效接口/过长报文执行释放。已读分支没有逐包重新读取 VNI。

这是比“FOE中有动作7”更完整的收包协议，但仍只是静态调用链：不能据此认为描述符里保留了 VNI，或认为原厂这条分支已经在当前镜像上运行。marker也不是普通报文里的可信VLAN值；新代码必须同时检查描述符来源、实验FOE所有权和接口生命周期。

当前开源 `airoha_eth.c` 在完成 scattered frame 后读取 reason/hash，给普通 DSA 报文附加端口metadata，随后走正常 GRO。它没有对应的隧道marker/虚拟接口恢复分派。实验hook应在完整skb形成之后、DSA metadata选择和PPE学习之前取得原始msg0/msg1/msg2；不能在每个fragment上分别处理，也不能先把0x7298当DSA端口号。

### 7.2 action7 是回流候选机制，不能直接当 LAN 输出动作

新反编译的 `PpeSetInfoBlk2()` 确认其第二参数写到 IB2 `[8:5]`。因此 `PpeSetForcePortInfo(..., magic=0x7298)` 的 `PpeSetInfoBlk2(...,4,...)` 确实设置 PSE端口4；当前AN7581驱动枚举将4定义为 `FE_PSE_PORT_PPE1`。这指向PPE回流，不能把参数4解释成CPU端口或LAN4。

`PpeSetPortInfo()` 对 `0x7297..0x7299` 把magic写入IPv4 FOE字节偏移`0x2e`，即word11高16位；`PpeSetExtIfNum()` 对`0x7298`查找`DstPort[0xe2..0xf5]`，把接口号写入扩展状态与条目动作字段。与上述RX协议合看，已经能定义“规则标记—RX描述符—虚拟接口”的候选关联。尚未证明所有动作间的硬件转换顺序、首个发送者，以及多个VNI在回流查找中的隔离。

```mermaid
flowchart LR
    OUTER["外层UDP报文 / 当前可见外层学习键"] --> RULE["候选action7 + 隧道模板"]
    RULE --> PPE["厂商设置PSE端口4：PPE1回流"]
    PPE -. "待实机核对实际剥头、标记与匹配键" .-> RX["QDMA marker / virtual_if"]
    RX --> CPU["厂商恢复VXLAN设备并netif_rx"]
    RX --> PROBE["新实验后端：捕获后丢弃"]
```

实线代表静态代码中明确的操作，虚线是尚待测量的硬件连接。CPU剥头后以`0x728d`回注的路径仍然存在，与此候选机制分别计数和验收。

### 7.3 规则接入还受内核生成条件约束

已直接读取CCS上本项目准备好的Linux6.18.60源码：`nf_flow_rule_match()`只有在反向`dst->lwtstate`含TX tunnel info时才增加ENC地址/VNI匹配；`flow_offload_decap_tunnel()`也以反向lwtstate为条件，且反向`FLOW_OFFLOAD_XMIT_DIRECT`会提前返回。因此，代码中存在`FLOW_ACTION_TUNNEL_DECAP`并不意味着当前普通VXLAN netdevice测试一定生成这个action。现有扩展识别VXLAN egress，不能直接把这段接纳逻辑用于ingress。

第一版实验采用显式测试规则，不伪造netfilter没有提供的outer/VNI条件。以后若接入自动flow offload，需要在原有完整匹配键白名单基础上单独增加VXLAN ingress识别及严格的ENC mask检查；缺少匹配字段时返回`-EOPNOTSUPP`，保留Linux软件处理。

### 7.4 已具备的编码依据与仍需实验的事实

| 项目 | 准备度与代码边界 |
| --- | --- |
| FE五组SRAM读回 | 可直接实现；与写入共用`ppe_lock`，一次只持锁操作一组，失败不返回伪造数据 |
| RX描述符字段提取 | 可直接实现纯函数与测试；实际消费报文还需所有权/完整帧/生命周期检查 |
| action7候选模板与FOE编码 | 可写实验builder，保留原始学习键；使用自有动态槽，不能假定厂商固定槽1/4可安全共用 |
| marker到VXLAN设备恢复 | 可写受控登记/撤销接口；实验只捕获并丢弃，不据marker直接投递到租户接口 |
| action7逐包剥头及动态槽适用性 | 必须由实验固件抓包和SRAM读回确认；控制字/宏名不代替硬件执行证据 |
| VNI/内层key隔离、校验和及ECN | 未证实；不同VNI、不同内层端口等负例通过前，禁止自动BIND到LAN |
| 普通VXLAN ingress的nf_flow_rule形态 | 源码条件已明确，实际测试规则还未采集；不能声称现成TC/nft路径已经支持 |

如果action7剥头后丢失VNI而硬件又没有逐包校验，就拒绝该硬件模式，继续Linux软件解封装；不能用“控制面只登记一个VNI”代替数据面隔离。CPU/PPE协作方案也必须先证明回注域与普通物理流量之间的匹配隔离，不能借此绕开同一问题。

## 8. 后续分析的证据索引

本轮没有访问DUT、刷机、修改网络配置或重跑吞吐测试；设备状态描述沿用第6节对应的上一轮记录，不作为本轮新核验。原始MCP响应、伪代码与`REA-EVIDENCE.tsv`、`SHA256SUMS`保存在本地和CCS的`output/vxlan-decap-readiness/`。REA会话已关闭，分析snapshot保留在CCS共享REA的`/workspace/workspace/`。

| 新增分析对象 | SHA-256 |
| --- | --- |
| 原厂`qdma_lan.ko` | `b0f4015b65178be27ff705fc278c3ece051307a18a7c7e424936724624cad8e1` |
| 原厂`eth.ko` | `c3aac3e4f04698243f615733bf3940c740d84cdb10f317b7a4c4e44ce8d96ea4` |
| 原厂kernel导入包装`kernel_exact.elf` | `68fe201e8690c7330b4dda4162a6efa3e90c759afbbcbd32d69947bdbd1f1079` |

kernel ELF为既存的分析导入包装，不把其文件哈希当成原始闪存镜像的哈希。hw_nat/eth在两个样本namespace中的文件名不同，复用依据是完整内容哈希相同。

| 结论 | REA Evidence ID |
| --- | --- |
| QDMA RX提取marker/virtual_if及前置hook | `ev_180a3f81e8c142e6551ebbc008d9cba5f3372e3b2dedf11e697620a1ac0a1417` |
| 隧道接收handler、action7模板、强制端口调用 | `ev_3391502ba9a905bedeeea248fb1ae714870e177ac78a00733350e86a40901cef` |
| IB2端口编码及隧道接收hook初始化 | `ev_42d7a36902cd3136f0cf8edd840674d967cdd6e23ac68eed06aa36cba27bf145` |
| magic写入FOE与虚拟接口关联 | `ev_4bc8457d14e199c87f3afa0c93dd6f842e2b776a627db5551a91360ce781670c` |
| QDMA TX从元数据高16位取得magic | `ev_5f921c39649ba0e7d4bd81aceddd4807531130965ae4fac2d89775566ff302fe` |
| 原厂VXLAN收发与ECNT hook位置 | `ev_0bc03b1a2f2d3ac112cb0f8dfe312a87224fef26e3dc60d2dfb46eb79291c777` |

先前只搜索`MOV W/X,#0x7298`没有覆盖其他立即数构造方式。本轮另检索hw_nat、eth、qdma_lan、qdma_wan的MOVZ/MOVK移位形式，并追查元数据和RX描述符；hw_nat仍只找到两个直接比较消费者。该有界搜索没有确定最初生成TX magic的完整来源，不据此断言软件或硅片没有相关能力。kernel全量符号响应超过MCP预算时，已导出完整保留Evidence再筛选；没有使用被截断的控制台预览作为全量搜索结论。

## 9. 独立驱动实现与硅片实测（12月03日）

### 9.1 已交付代码

- overlay新增`airoha_vxlan_table.h`与`airoha_vxlan_decap*.h`：同控制器SRAM读回、原始RX描述符捕获、action7候选编码、单规则实验状态和限时撤销。
- 仍只修改独立992补丁中的私有接入点，不修改上游VXLAN/netfilter核心、既存fork补丁、98K固件或ClankerNPU。
- 普通构建默认关闭实验；仅`VXLAN_LAB_TEST=1 VXLAN_DECAP_PROBE=1`生成实验启动参数。实验文件`/sys/kernel/debug/ppe/vxlan_decap`为root可读写，另有CAP_NET_ADMIN检查。寄存器读回文件root只读。
- 实验仅接受CPU输出口0；厂商PPE1回流口4因缺少独立出口隔离而拒绝启用。没有把这次CPU输出结果外推为PPE1、NPU98K或全CPU绕过已通过。
- 按实测增加规则接纳限制：VXLAN ingress或ENC地址/VNI匹配返回`-EOPNOTSUPP`，不作为普通内层流绑定到物理入口。实验后端不注册自动解封装能力。

### 9.2 主动试验的隔离与恢复

独立代码审查发现：依靠预期marker/hash捕获会漏掉尚未认识的变换报文；仅撤销FOE也不能证明QDMA/FE/PSE内没有残留。当前baseline没有经过验证的在线排空接口，因此实际试验采用更窄的执行条件：

1. 软件流表必须为空；扫描全部可见FOE确认没有BIND；自动规则下发和RX学习绑定暂时被实验状态阻止。
2. 从动态槽32–63中寻找软件无主且五组SRAM全零的槽。先读回验证完整模板，再提交FOE并比较除时间戳外的全部稳定字段。
3. 提交FOE前锁存**所有QDMA RX隔离**，hook位于GDM识别、PON控制分派和skb分片组装之前。之后不再以报文内容/marker/hash作为允许进入网络栈的依据。
4. 看门狗2秒撤销规则，64个返回描述符也可提前触发撤销。先失效并读回FOE，再清模板；本次用过的槽禁止在同一次启动中复用。
5. 即使撤销成功，RX隔离也保持到重启。DUT本地脚本保存输出，独立45秒超时负责强制重启。每次试验只有一个主动规则；测试后核对槽32的17个word全部为零。

这些规则使试验期间管理和正常收包短暂中断；它是专用实验路径，不能作为产品解封装后端。原始DMA记录的`consistent=0`表示没有执行组帧一致性判定，不能误解为已发现分片身份冲突；被动完整skb记录另行标注一致性。

### 9.3 初始化与拒绝原因已定位

本轮重新核对开发机8.20经8.1到199.100，上游NAT后设备观察到源199.1；.44的测试流量使用eth0/99.179经99.1，管理网卡eth1仍为8.44。

开机未发生卸载请求时PPE尚未初始化，测试报文descriptor hash为0x7fff；使用`.44 curl --interface eth0`产生真实LAN→WAN TCP请求后初始化。管理网卡直接访问8.20不能替代该步骤。

初次请求返回`-EBUSY`，新增诊断确认`stage=2 initialized=1 software_flows=2`。删除初始化TCP连接后立即停止防火墙，仍可能留下待异步删除的软件条目。保持防火墙回调5秒等待GC，再停止防火墙后，实验实际观察到`software_flows=0`，才允许后续建表。没有删除或绕过非空流表检查。

首个请求在内核已经进入CAPTURE而shell printf报告失败，采集脚本过早重启。改为把完整命令写到普通文件，再用一次`dd`写入debugfs，并以读回`quarantine=1`为准；后续得到完整捕获。未把早期无捕获的试验当成硬件不支持。

### 9.4 硬件剥头结果

实验固件`r43418-24943585a5`，外层`199.1:55237→199.100:4789`，VNI237，原始学习条目`00c84 UNB IPv4 5T`。动态槽32写入并读回：

```text
template: 80001245 00000000 00000000 00000000 00000000 00000000
          00000000 c0a8c764 c0a8c701 00000000 00000000 00000000
          00000000 00000000 00000000 0000ed00 00000000
FOE word8=e0000000 word10=e27f0060 word11=72980000
```

返回原始QDMA记录：

```text
msg0=1ca60000 msg1=23160c84 msg2=e27f000e len=63
```

解码得到marker0x7298、虚拟接口0xe2、CPU reason0x16、FOE索引0xc84。输入113字节，输出63字节，差50字节；输出直接从内层Ethernet MAC开始，内层IPv4/UDP和标记payload保持一致。DMA hook只复制原始字节后丢弃，没有CPU剥头操作。首轮完整捕获含21个这样的VNI237/41001帧；其余记录包括普通管理/网络流量，不计作隧道返回。

这证明当前候选程序确实执行了硬件剥头并送CPU。没有证明内层转发卸载、ECN/校验和/MTU完整语义、PPE1回流或动态固定槽等价性。

### 9.5 相同外层元组的隔离负例

保持同一个socket、外层五元组、slot32和VNI237模板。交错发送VNI237/41001、VNI238/41001、VNI237/41003，通过内层payload中的VNI/序号和真实UDP源端口关联收包。

| 返回的63字节剥头帧 | 捕获数量 | 描述符身份 |
| --- | --- | --- |
| VNI237，内层41001 | 12 | 同一0x7298/0xe2/0xc84 |
| VNI238，内层41001 | 10 | 同一0x7298/0xe2/0xc84 |
| VNI237，内层41003 | 9 | 同一0x7298/0xe2/0xc84 |

**这条已编程的action7路径没有阻止VNI238继承VNI237的虚拟接口身份。** 不能把它绑定到某个VNI的LAN输出，或依靠剥头后的descriptor恢复可信VNI。对内层端口不敏感本身可用于隧道级剥头，但不能把这个outer-only条目当成某条内层连接的硬件转发规则。

结论限定为本次parser/FOE/CPU输出组合，没有证明芯片所有classifier模式都不能校验VNI。若继续追求完整卸载，必须先找到并验证硬件逐包VNI匹配或独立的可信回注域；“固定一个VNI”“CPU先检查首包”不足以补齐该要求。因这一前置条件失败，本轮没有继续LAN转发、PPE回流和长时性能测试，也不推进自动解封装Task5。

### 9.6 Linux软件回退

在重启后无主动规则、`quarantine=0`的状态创建vx237（VNI237），捕获VXLAN接口入方向。相同socket交错发送上述三种报文，每种10包。pcap中只出现VNI237/41001的10包及VNI237/41003的10包；VNI238的10包没有出现在vx237。tcpdump报告20包、kernel drop0；实验记录30个外层报文、dropped0，硬件BIND表无对应条目。

这验证了Linux软件解封装和VNI隔离的接口交付；没有把接口pcap当成应用层吞吐验收。测试临时接口已删除，防火墙恢复，.44经99.1外网ping2/2成功；30项配置哈希与刷前一致。解封装收尾固件已关闭实验启动参数。

### 9.7 构建与原始数据

两次实验固件都使用Actions合并配置、CT-only/noHonk、实际rootfs APK inventory和内核ABI检查。实际包含362个包及Web/LuCI、GPY211C、VXLAN文件。CCS8核，无CPU quota；保留toolchain、staging/build、下载和ccache。窄编译后核对准备树指纹再确认prepare stamp，完整构建日志没有删除Linux目录。窄编译已统一使用缓存中的pahole，消除工具版本差异；最终构建仍出现较多Kbuild编译调用，尚未确认已消除所有无关重编译，不把保留准备树等同于只重编目标驱动。

| 镜像源版本 | CCS构建输出 | SHA-256 |
| --- | --- | --- |
| `2cecbd92c2` | `output/2cecbd92c2d4.gqG9VVq1/` | `e7e0cc106afab40ec484d090ef92d8e91960a451bf4601fa414881dc7e91ec8d` |
| `24943585a5` | `output/24943585a501.yBddGj0I/` | `cb8d9dc23fa60207b40c3efa191bf4a511ce9cf3d81aad05802bd2042bd1d74b` |
| `55392f1ee4` | `output/55392f1ee45e.n2ttYrgB/` | `1c61a0a904ecb872e0795cfcc192b52196e9d1e1b926fe5b85f655b37f9b8f9d` |

最终镜像构建退出码为0，输出362个包，内核ABI为`6.18.60~842ce5f9f2be42c555446dfb6ebbc051-r1`；实际rootfs核对了uhttpd、Web入口、MaxLinear自动加载及`mxl-gpy.ko`、`vxlan.ko`。最终配置只保留`airoha_eth.vxlan_encap=1`，没有`vxlan_decap_probe=1`。

2026-12-03最终镜像已通过板型检查、SHA256和`sysupgrade -T`，并从.44经99.1使用默认保留配置的`sysupgrade`刷入。刷前备份`preflash.tgz` SHA-256为`93263be582c3d6eea831de58137f9da89a483054318d419b7cc8638ad5117c06`；重启后运行版本为`r43420-55392f1ee4`，30项`/etc/config`哈希与刷前一致。Web根路径返回HTTP 200；通过实际LuCI表单登录后状态页也返回200（未登录的403为登录页），WAN `lan1`载入`mxl-gpy`且carrier=1，默认路由为`192.168.199.1`，设备到上游和1.1.1.1各2/2 ping成功；.44确认源99.179、首跳99.1，经eth0访问1.1.1.1为3/3成功。最终系统没有debugfs可写的`vxlan_decap`入口，实验隔离状态未遗留。

两次实验原始文件在本地`output/vxlan-decap-device/`和`.44:/data/tmp/ponwrt-vxlan-decap/device/`，含成功/拒绝试验的采集、完整模板读回、FOE、trace、pcap和配置哈希；本地有`measurement-summary.json`及`SHA256SUMS`。配置备份不提交Git。

最终固件另保存在本地`output/vxlan-decap-final-image/`，刷机备份、哈希和重启验证记录在`output/vxlan-decap-final-device/`及`.44:/data/tmp/ponwrt-vxlan-decap/final/`。本轮没有执行完整硬件解封装长时测试：VNI隔离已失败，生产接入的前置条件未满足。下一步应针对硬件VNI匹配/保留或CPU验证后可信回注域重新取证，而不是放宽当前接纳条件。


## 10. CPU验证后的可信回注域调查（12月03日）

### 10.1 新一轮REA执行与样本身份

共享REA HTTP MCP旧会话已过期；在CCS通过同一服务重新初始化会话，
复用既存样本并核对SHA-256后继续分析，没有改用本地反编译。
`hw_nat.ko`仍为`89c0abc88f666a3fdae5eb467d855a1b92396bb6a9907fd69fe9dbb4e175dc53`，
`fe_core.ko`为`4312c066abf1d565f7104f96bb4c146bf2200203cef48ab77a62448ea310ae1c`。
两次原生会话均已保存独立snapshot并关闭。
完整响应、伪代码、`REA-EVIDENCE.tsv`和哈希保留于本地及CCS
`output/vxlan-reinject-domain/`。

### 10.2 排除把静态表区选择误认为逐包身份

`FoeHashFun()`的额外表区选择读取参数结构byte0x68，即此前伪代码的
`param_1[0x1a]`低字节。新追踪到它唯一已解析直接调用者`FoeAddEntry()`：
此函数从输入API结构byte0xb8取值，放入临时哈希参数byte0x68。
汇编同时确认`ldrb [x19,#0xb8] → strb [sp,#0x174]`；临时结构基址为
`sp+0x10c`。另一调用链从用户指针复制0xc0字节，再执行`FoeAddEntry()`；
`ppeHookAddFoeEntry()`则直接转交API指针。因此，这个分支是静态规则下发
的表放置参数，不能据此声称每个CPU回注报文都携带独立硬件域身份。

真实收发建表的`PpeTxHandler()`从skb的FOE索引（byte0xce）读取硬件
已学习条目，再解析、填充动作并调用`setPpeEntry()`。它没有通过上述
静态API重新生成接收报文的匹配身份。静态hash表区选择与实际入口到
PPE/UNB key的联系仍需实测，不能混用两者。

### 10.3 VLAN、channel和TLS仍不是已证实的隔离机制

已保存的原厂`SendToPpe()`路径为CPU按VNI选择设备后插入VID e2..f5，
再调用`offload_eth_fast_tx_hook(skb,7)`。新核对QDMA fast hook：参数7写入
TX msg0的channel位[7:3]，msg1常量`0x7f4007ff`的FPORT为4（PPE1）。
QDMA ring7来自独立的descriptor队列选择；channel7、QDMA ring7、
PSE端口7是不同字段，不能把调用参数7命名为
“CPU7独立入口”。软件magic728d本身也没有在该hook中建立硬件match域。

`foeHashTlsTypeSet()`修改PPE配置寄存器0xe88的bit8/9/10；
`ecnt_ppe_tls_add()`检查source port并配置VID/模式。已读的这些接口
没有给出任意24bit VXLAN VNI的逐包匹配或CPU来源认证。
另一方面，`fe_core`同名TLS接口维护了VLAN/port的软件结构，不能仅按
TLS名字推定它与PPE哈希隔离是同一机制。本次有界搜索不等于证明芯片
所有classifier都不具备相关能力。

当前开源IPv4条目和软件hash只显式包含原始IP/端口；L2B则有不同布局
及ingress_vlan字段。L2B字段不能直接套用到IPv4表型，更不能用软件
首包检查替代后续硬件逐包匹配。

### 10.4 下一步代码的边界

已新增私有overlay `airoha_vxlan_domain_impl.h`，由原有VXLAN lab后端
注册`/sys/kernel/debug/ppe/vxlan_domains`，权限0400、无写入口。
固定读取PPE0/1 global/flow/table/hash、两个default CPU-port word、
GDM1–4 ingress/forwarding与CDM1–2 forwarding。记录版本、jiffies、
初始化/停止/隔离状态，完整保留寄存器地址和raw word，并解码16个
默认CPU端口nibble。读取不发起SRAM命令、不清计数器、不发送报文。
复制时遵循flow mutex→PPE锁顺序，seq格式化在解锁后；GDM开停受RTNL
保护，仍可能与部分读取重叠，因此它是一次有界观察，不是全局原子快照。

此时还不能下发CPU回注实验：必须先证明PPE miss的实际CPU出口、
PPE2启用/表区边界及物理入口不能伪造回注身份。全DMA隔离只拦CPU收包，
不阻止PPE直接向物理口输出，不能拿它代替出口隔离。

| 新结论 | REA Evidence ID |
| --- | --- |
| FoeHashFun唯一已解析直接调用者 | `ev_15bfe52cda46ed2259953e9eb8b3e394ba1272a68a8bfacdf4ce8a7e9d4c4035` |
| FoeAddEntry输入字段到临时hash参数 | `ev_664c9eed727493f130d9eb8e9789a0184da73897738fd40071de16be20249957` |
| byte0xb8/0x68汇编交叉确认 | `ev_acb3c303a95d1f1359d6fe5ded27ff8224afcbab4118a3f7eadb29ecb82428db`、`ev_50c8a1c55b874a71413c3b830dd07972774d653b57362260ad972cbec8e8c876` |
| 静态API用户复制与hook调用者 | `ev_a39dece88fd8d569f465b4b0e0a0b13551fd4bdada8cacff1c9ef3208b111b7e`、`ev_3b5ab878a4f2f35c1232b98f19872a0888d7c88c5f54f842cbd9056d7f3eaa14` |
| PPE TLS配置与source-port检查 | `ev_7be2774084b4314b15416644885778e302a28ab6bc755ede7adafc34d5ea5854` |
| FE TLS API与软件配置分派 | `ev_0a169f4b4d75282dae58471e0f6750eaf0406692efd9339fcc96e96d78629488` |


### 10.5 窄编译与缓存修复的实测

此前`ccs/check-vxlan.sh`直接调用Kbuild，自行指定CC/CROSS_COMPILE，
没有沿用正式OpenWrt的KCFLAGS、HOSTCFLAGS和构建时间戳。这使后续完整
构建认为许多对象的命令行发生变化。现在从`target/linux/airoha`调用
OpenWrt的`KERNEL_MAKE`，时间戳从当前准备树`version.date`生成。
注入的诊断make target不向递归Kbuild传播：在递归边界清空MAKEFLAGS，
并显式传入实际CPU数量。构建锁、成功后指纹记录和prepare复用检查保留。

初次运行发现外层单引号字符串中注释含apostrophe，随后又发现GNU make
会把`--eval`传播到递归Kbuild；两次失败分别退出127/2，未产出镜像。
修复后`9881656cd11e.vxlan-20261203T004911Z`退出0，8核、无quota，
目标驱动目录只CC了`airoha_ppe.o`；另有BTF宿主工具更新。

完整构建`9881656cd11e.gCoeCYw2`退出0，内核阶段66.15秒，仅CC
`init/version.o`与`init/version-timestamp.o`。抽查`net/ipv4/ip_input.o`
及`.ip_input.o.cmd`的mtime、大小和命令文件内容均保持不变。模块重新链接、
BTF与镜像打包仍按依赖执行，不将它们描述为无需生成。该结果只证明当前
兼容准备树的迭代，没有声称跨Linux配置/工具链/补丁基线也可复用。
完整比较记录为`output/vxlan-reinject-domain/kernel-reuse-result.json`。


### 10.6 新诊断镜像的实机结果

已通过板型、SHA256及`sysupgrade -T`核验，导出备份后保留配置刷入
`r43425-9881656cd1`。镜像SHA-256为
`f02e7bafb64baee0cbcd6fd48b3e85c3983f2db424c82c61cf90f26e243f84e0`，
仍是CT-only/noHonk、362包、内核ABI
`6.18.60~842ce5f9f2be42c555446dfb6ebbc051-r1`。
新只读文件0400可用，decap probe参数为N、可写实验入口不存在。

初始化前`ppe_initialized=0`、两组flow_cfg均为0，尽管global寄存器
bit0已经为1。因此仅看enable位不足以认定PPE已经准备好。
从.44强制eth0发HTTP seed，路由确认源99.179、首跳99.1；开发机HTTP
server观察到源199.100，证明确经DUT WAN。之后初始化标志变为1：

| 配置（初始化后） | PPE0 / 原厂PPE1 | PPE1 / 原厂PPE2 |
| --- | --- | --- |
| global | `00078743` | `00078743` |
| flow | `06b9f300` | `06b9f300` |
| table | `83c0cfb4` | `8bc0cfb4` |
| hash | `30001101` | `30001101` |
| default CPU word0 | `00000500` | `00000500` |
| default CPU word8 | `00000000` | `00000000` |

两个PPE的input2默认CPU端口为5，其余已解码nibble为0；这只是默认
出口配置，不是入口授权或VNI匹配。GDM1/3/4 forwarding raw分别为
`07f04444/17f14444/17f14444`，其中nibble4表示硬件命名的PPE1，即
零基PPE0。GDM2的`07f18888`指向硬件PPE2，即零基PPE1。后续驱动补丁
还允许GDM3/GDM4在WAN/QoS模式下切换到硬件PPE2。当前快照没有证明
第二张表是CPU专用域，也没有完成这些物理模式的入口负例。

收尾30项配置哈希与刷前完全一致。Web根路径200，实际LuCI表单登录
302后状态页200；MaxLinear GPY211C绑定、carrier1、WAN默认路由正常，
.44经eth0/99.1对1.1.1.1三包全通。删除测试seed连接，停止开发机HTTP
server；没有新增VXLAN设备或激活解封装试验。新后端计数显示rules0、
templates0、blocked0、fatal0，快照quarantine0。

固件及构建记录在本地`output/vxlan-domain-image/`；设备快照、
升级记录和备份在本地`output/vxlan-domain-device/`及
`.44:/data/tmp/ponwrt-vxlan-domain/`。备份SHA-256为
`15f76c90f38d397718bd6e4f8f8441574621b5929b181c873405f66ca8bfa529`。

下一阶段仍以两项未解事实为准入条件：硬件逐包VNI/key匹配，或物理
流量无法伪造的CPU回注域。当前证据不足以接入生产解封装；新增诊断
为后续CPU出口/学习键对比提供现状依据，不改变该结论。


## 11. CPU/PPE回注域实测（12月03日）

### 11.1 有界试验和隔离条件

诊断固件只接受root和`CAP_NET_ADMIN`通过debugfs发起一次固定试验。
每次向指定PPE同步提交6个64字节IPv4/UDP帧，分别为无VLAN、VID226、
VID227各2个。内层五元组固定为
`198.18.238.2:41011 → 198.18.238.1:41012`。提交前确认PPE已初始化、
BIND表为空、NPU和两个WED都未连接，并关闭本机WAN和Wi-Fi。四组
GDM TX channel寄存器清零并读回，全部DMA RX随即进入只能由重启解除的
quarantine。独立45秒强制重启看门狗覆盖脚本异常。

.44在隔离窗口从LAN物理口发送相同头部的6个对照帧，只把payload最后
一字节改为`0x50`，从而不改变硬件学习键。外部tcpdump只观察到这6个
物理发送帧，没有观察到payload末字节为0的CPU试验帧逃逸到LAN。
两轮均提交6/6、失败0，GDM1–4 TX gate均从`ffffffff`变为`00000000`，
内核日志没有Oops、BUG、WARNING或panic。所有RX仍被丢弃，未形成
生产转发或BIND规则。

### 11.2 PPE0结果

向PPE0回注的6个CPU帧和LAN物理入口的6个对照帧全部返回FOE hash
`0x1b3c`。三种VLAN形态的20字学习快照中，除第一个随时间和报文进度
变化的控制字外，其余19字完全相同。这个结果没有显示VID226/227建立
独立表域，也没有显示稳定的CPU与物理入口差异。快照中虽然含测试
payload，不能据此把payload认定为硬件匹配键。

CPU返回descriptor的msg0为`00000038`，msg1高位为`200d/200e`；LAN
物理返回msg0为`00010000/00410000`，msg1高位为`2a8d/2a8e`。这些
descriptor差异可以在CPU收到报文后区分来源，但没有进入已读出的FOE
学习键，不能授权后续硬件逐包转发。

### 11.3 PPE1结果和可信域判定

向PPE1回注的6个CPU帧进入hash`0x3b3c`，同一窗口的LAN物理帧仍进入
PPE0的`0x1b3c`。这证明本次CPU回注可以选择第二张表，且GDM1/LAN
对照流量没有随之进入第二张表。

这个结果尚未证明第二张表是CPU独占域。寄存器中的GDM1/3/4
`...4444`指向硬件PPE1，即零基PPE0；GDM2的`...8888`才指向硬件
PPE2，即本次CPU选择的零基PPE1。驱动还允许GDM3/GDM4在WAN/QoS模式
下切换到硬件PPE2。试验为了安全在回注前关闭GDM4、PON和WED，没有在
同一quarantine窗口覆盖GDM2或GDM3/GDM4动态WAN模式。因此只能证明
CPU可选择第二张表且当前LAN/GDM1对照流量仍在第一张表，不能外推成
所有物理流量都无法进入第二张表。

因此，零基PPE1表区、VID e2/e3、QDMA channel或descriptor来源位目前
都不能作为CPU验证后的可信授权。硬件逐包VNI匹配仍未找到；第二张表
还缺GDM2及GDM3/GDM4动态WAN模式的物理入口负例，CPU/PPE回注域的替代
条件也未通过。没有继续实现CPU-output BIND规则，IPv4 VXLAN自动
解封装保持软件路径。

### 11.4 首次恢复和产物

最终关闭探针的镜像来自版本`0c033770e6`，SHA-256为
`7885eb65edb3d2f94fda01aafa7f6361ba897afc3925c61b02c0bcd3fce38e71`。
板型、镜像哈希和`sysupgrade -T`通过后，以默认保留配置方式刷入。
刷前备份SHA-256为
`c80a166bfaa946954a7f8d3a302fe2ada759c5e9c75d6e802854608fd1a9cc0b`。

重启后运行`r43431-0c033770e6`，启动参数只保留
`airoha_eth.vxlan_encap=1`，可写`vxlan_decap`入口不存在。刷前和刷后
30项配置哈希完全一致。`lan1`绑定MaxLinear GPY211C、1Gbps全双工且
carrier正常，默认路由为`192.168.199.1`。DUT到网关及1.1.1.1各2/2，
.44确认源`192.168.99.179`、首跳`192.168.99.1`后到1.1.1.1为3/3。
Web根路径200，LuCI空密码root表单登录302，登录后状态页200。

原始PPE0/PPE1记录、pcap、日志和哈希位于本地
`output/vxlan-reinject-trials/`。最终镜像和设备验收分别位于
`output/vxlan-reinject-final-image/`与
`output/vxlan-reinject-final-device/`，配置备份不提交Git。

### 11.5 最终复核和代码修正

最终复核发现两轮实测固件只瞬时读取WED active状态，没有与WED自己的
`hw_lock`串行化。两轮脚本都先执行`wifi down`并卸载`mt7915e`，归档中
没有重连证据；这个条件仍不能被表述成整个quarantine期间的不变量。
它不改变已经捕获的hash和80字节快照，但会削弱“所有可能的硬件入口均已
隔离”的证明，而本节本来就没有据此授权BIND。

后续代码修正增加了reboot-latched WED attach block。实验入口在WED的
`hw_lock`下确认没有已发布设备并锁存block，`mtk_wed_assign()`在同一锁
下拒绝新设备，准入结构也要求该block已经建立。锁存与RX/TX quarantine
一样只由硬件重启解除。host负例先验证缺少这个字段时编译失败，再验证
未锁存时拒绝准入；完整VXLAN host suite为9/9。

仍保留三个归档限制：TX构造的msg0/msg1没有单独保存，脚本的简化
`latched/refused`状态需要结合原始`after/capture`区分部分提交和无返回，
最终`sysupgrade -T`记录保存了签名成功输出但没有单独保存退出码。因此
结论依赖现有原始RX descriptor、提交计数、镜像签名和重启后版本的组合
证据，不把这些限制描述成已经额外测量。

### 11.6 WED修正后的构建与最终恢复

WED修正提交`5b0790f813`首次构建因prepared-tree补丁指纹变化而拒绝
复用；按正常prepare路径重试，发现新增hunk的行数写错，停在patch解析
阶段。`6cf9266bb0`修正两处行数后，完整构建
`6cf9266bb087.x1prjvvy`退出0。保留了toolchain、下载及ccache，内核补丁
变化按OpenWrt依赖重新prepare；没有用手工touch绕过本次补丁不匹配。

镜像SHA-256为
`7ffd488b64edb02d65fd98ffdca519df043a4920e4e3f86b5c6e6e67e1ba82ea`。
CT实际rootfs的362个包、Web/LuCI、MaxLinear和VXLAN文件检查通过，内核
ABI仍为`6.18.60~842ce5f9f2be42c555446dfb6ebbc051-r1`。探针为关闭状态。

`8f955edc97`仅更新窄编译脚本，把WED的C/header纳入暂存和prepared
指纹。核对完整构建成功及其源补丁一致后更新旧窄编译基线，执行
`8f955edc976a.vxlan-20261203T040431Z`退出0，exact reverse/apply覆盖
新增WED文件，8核且CPU quota为`max`。该次Kbuild未重编以太网驱动，
只有BTF宿主辅助工具生成。

新镜像已下载到.44，核对板型和哈希，归档`sysupgrade -T`退出码0后保留
配置刷入。刷前离机备份SHA-256为
`cc53b88337b83c75a90cec964ac860faa782d432d753fb7a315d2c4fa00c994a`。
最终运行`r43434-6cf9266bb0`，30项配置哈希一致；probe参数N，可写实验
入口不存在，quarantine0。GPY211C以1Gbps全双工连接，默认路由经199.1，
DUT到上游和1.1.1.1各2/2，.44经eth0/99.1到外网3/3。Web根路径200，
LuCI登录302，登录后状态页200。

本次只验证WED修正的host准入测试、完整固件编译和正常运行恢复，没有
再次开启探针，也没有实测quarantine窗口中的WED重连拒绝。仍需该负例
以及第二表的物理入口/动态WAN模式验证后，才能评估CPU-output BIND。
TX descriptor单独归档和脚本状态/延迟检查留待下一次探针前补齐。
产物位于`output/vxlan-reinject-wed-fix-image/`、
`output/vxlan-reinject-wed-fix-check/`及
`output/vxlan-reinject-wed-fix-device/`，备份继续不提交Git。


## 12. WED锁存与WAN同元组回注验证（12月03日后续）

### 12.1 验证范围与准入结论

用户授权先证明可信回注及物理入口隔离，通过后才接入CPU解封装、PPE反向NAT和LAN转发。本轮补齐WED重连负例、默认GDM4/WAN与CPU同元组的完整学习快照，**仍未通过全部物理入口隔离验收，因此没有实现或启用生产回程BIND。**

诊断仍限于新增overlay和独立992。新增固定WAN元组profile、每个TX的实际msg0/msg1、boot-probe-only的`fence_wed`及有边界的`peek HASH`。peek调用现有PPE锁和FOE读回helper，只复制80字节条目，不提交BIND。实验输入不能自选报文、输出动作或任意寄存器。普通VXLAN ingress/ENC规则继续软件回退。

### 12.2 WED重连负例通过

在诊断固件上先`wifi down`并卸载mt7915e，状态为active0/0；执行fence_wed后，block=1。重新加载mt7915e的日志明确出现

```text
wed assign: WED1 attach blocked by VXLAN lab quarantine
```

重新加载完成6秒后的诊断读数仍为`wed_blocked 1 wed_active 0 0`，没有注入报文或开启RX quarantine。普通WLAN驱动加载成功不被当成WED接入成功。重启后block恢复0、WED1重新active，说明锁存及重启恢复行为都实际发生。

首个脚本用shell printf直接写debugfs，命令已锁存但后续步骤未完成；该次不计为重连拒绝成功。重试使用请求文件加单次dd写入，完整保存fenced、模块重载、after-reload和内核日志。旧记录保留，没有改写失败尝试。CPU试验脚本也修复了delay下界在`&&`左侧导致set-e不退出的问题，1/2/-1/非数字在设备访问前被拒绝；写入失败、部分提交与6/6提交分类分别记录。

### 12.3 默认WAN与CPU同元组分表

开发机8.20经首跳8.1向DUT199.100发送40个有限UDP对照，源端口55237、目的4789，payload以PONRINJ开头，UDP checksum为0。DUT lan1抓到的源已被RouterOS改为199.1。该payload不是合法VXLAN头，本次测的是IPv4/UDP学习域，不是一次VXLAN解封装或NAT应用收发验收。

| 输入 | 实际五元组 | 表/索引 | 状态 |
| --- | --- | --- | --- |
| GDM4默认物理WAN | `199.1:55237 → 199.100:4789` | 零基PPE0，`0xc84` | UNB |
| CPU显式选择第二表 | 相同IP/端口 | 零基PPE1，`0x2c84` | UNB |

物理WAN读回的`0x2c84`当时为空。随后关闭WAN及WED，清除seed连接并等待回收，使用已有的四GDM TX门控、全DMA RX隔离及45秒强制重启执行CPU对照。六个64字节固定帧含无VLAN、VID226、VID227各2个，提交6/6、失败0，捕获6/6，全部返回0x2c84。实际构造的TX字为`msg0=00000038`、`msg1=7f8007ff`，四GDM TX bitmap均从ffffffff读回00000000。

物理WAN和CPU返回的80字节快照中，第一个控制字随时间/计数不同，其余19字一致，包含`c0a8c701 c0a8c764 d7c512b5`。这些读数支持在当前默认配置下的分表行为，不把快照中payload当成硬件匹配键。物理与CPU测量是顺序执行，未同时保持WAN开放，也没有执行CPU-output BIND判别。snapshot中的peek字段是上次显式读回的保存值，不是随CPU注入自动刷新的硬件快照。

### 12.4 未通过的准入门槛

为覆盖GDM4动态WAN/QoS模式，tc尝试创建及替换带offload的HTB根qdisc，均返回`RTNETLINK answers: Resource busy`，实际仍是原mq根qdisc，GDM4 forwarding仍为17f14444。因此该分支没有进入目标模式，不能记成物理隔离负例通过。源码存在WAN角色互斥检查，但本轮未对内核具体返回分支做动态探针，不将失败原因精确归因于某个设备。

GDM2/PON仍有指向硬件PPE2的配置，现有实验室没有有效光链路提供其实际入口负例。此前源码也表明GDM3/GDM4角色变化可以改用第二表。WED fence通过和默认WAN分表都不能代替这些条件。

**本轮准入结果为未证实，不是已证明芯片无法隔离。** 不强行绕过WAN角色互斥，不从未入包或模式切换失败推导可信。下一阶段需要显式的第二表资源保留及物理端口、PON、QoS、WED/NPU重新接入的统一互斥防护，然后验证实际正负例；当前未保留的第二表不能直接作为生产回程授权域。回程保持Linux解封装及软件NAT/转发。

### 12.5 构建兼容修复和最终恢复

首次合并上游后的完整构建在996补丁的调用上下文处失败。只调整独立992中的设备引用释放位置，使上游`rule->is_bridge`参数补丁可原样应用；没有修改996。之后窄编译复现了精确逆向992时的重叠上下文失败，尝试逆向整个996又被其既有上下文偏差拒绝。最终只在暂存副本中对一个已知调用参数做严格规范化，逆向/应用私有992后恢复bridge参数，再同步回prepared tree。异常数量或调用形态直接拒绝，三个Python用例覆盖往返恢复、旧基线和异常上下文。没有在真正准备树中移除上游bridge语义，也没有放宽patch fuzz。

诊断构建`e051534025a0.h1tfzawt`退出0，镜像SHA-256为
`46f910099b81fa0ca2f1505ad89bd97c93447edb032651985d3acfe553ee3e16`。
窄编译`80216d4e39b9.vxlan-20261203T081829Z`退出0，8核、quota为max。
最终probe-off构建`80216d4e39b9.1LVs2zDC`退出0，通过prepared-tree指纹核对并复用原树。两份CT实际rootfs均为364包，含Web/LuCI、GPY211C及VXLAN；只在显式VXLAN实验fragment增加tc-full用于QoS测量。内核ABI仍为`6.18.60~842ce5f9f2be42c555446dfb6ebbc051-r1`。host9个C测试程序和6个Python测试通过。

最终镜像SHA-256为
`0868e0610e8c2a53c2e07152f88ba3d584de9cce2f97e800bff0caa321f67b33`。
刷前新导出的离机备份SHA-256为
`5752489bc94db6614c15eb41c17bd0c22e3c4613957d1ec4ef75e56d6f55f18f`。
板型、镜像哈希和sysupgrade-T退出0均有归档，使用默认保留配置的sysupgrade。

最终运行`r43584-80216d4e39`，probe参数N，可写入口不存在，quarantine0。30项配置哈希与本轮开始前一致；GPY211C/carrier/default route正常，DUT到上游和1.1.1.1各2/2，.44确认首跳99.1后对外网3/3。Web根路径200，LuCI登录302、状态页200。专用HTTP seed服务停止，临时QoS未生效，重启恢复原mq及正常WED接入。原始日志、完整FOE、pcap、配置哈希、镜像与摘要在`output/vxlan-wan-isolation/`，备份和运行产物不提交Git。

## 13. 动态 WAN 角色冲突和第二表保留（2026-12-03）

### 13.1 实际进入动态 WAN/QoS

新增设备角色诊断证实：pon0 为 GDM2，WAN=1，即使没有 carrier，注册设备仍被 `airoha_get_wan_gdm_dev()` 选中。HTB 的 GDM3/4 晋升分支看到 GDM2 所有者便返回 EBUSY。adminDOWN 后该 WAN 标志仍在，不能靠关闭接口释放角色。

独立992和新增overlay提供仅 root/CAP_NET_ADMIN、boot probe 模式可用的 `park_pon`。必须所有 PON 设备 adminDOWN、无 carrier、端口 users0 且没有 TX_QOS，才清除 PON 的 WAN 角色；PON 重新打开被锁存拒绝直到重启。实测 adminUP 拒绝，adminDOWN 后停用成功，随后真正创建了 offloaded HTB。GDM4 的 WAN/TX_QOS 均为1，forwarding从4444变为8888；没有绕过活跃PON互斥。

同元组有限物理 WAN 报文 `199.1:55237→199.100:4789` 从默认模式的 `0xc84` 改为 `0x2c84`，与此前CPU第二表回注的索引相同。pcap确认实际收到报文。因此**未保留的第二表确实不是 CPU 独占域**，不是仅从源码推测的风险。

### 13.2 锁存第二表并拒绝入口迁移

`reserve_return` 要求PON已停用、PPE初始化、无BIND/软件shadow、无NPU及WED消费者，并保留现有自动BIND隔离。GDM2关闭RX通道并保持DROP，GDM1/3/4固定第一表，第二表的物理转发请求在中央设置函数被改为DROP；PON重开、GDM2 loopback、QoS晋升和PPE/NPU重初始化被拒绝。所有保留均持续到重启，读回失败也不释放。

第一份实验固件实测保留后：GDM1/3/4低16位均4444，GDM2为ffff，PON RX=0、loopback使能位=0。物理LAN学习为第一表`0x1b3c`，WAN同元组为第一表`0xc84`，第二表`0x2c84`读回全0；pcap同时确认LAN和WAN实际入包。PON重开及HTB晋升均返回EBUSY，寄存器保持原值。GDM2没有有效光链路，当前证据是RX硬件门控和重开互斥，**没有声称做过真实光口报文负例**；GDM3也没有独立接线发流证据。

### 13.3 运行时负例发现的两个缺口及修复

仅WED fence不足：运行时重载mt7915e时，WED被拒绝，但其独立98K NPU RX仍可初始化。新增 `airoha_ppe_get_dev()/put_dev()` 外部消费者计数，与保留发布共用flow mutex，保留拒绝已有消费者并拒绝后续消费者取得PPE引用。98K发布后的transport在卸载时保留DMA和引用，不能把卸载当成排空；实测external_users仍1，保留正确拒绝。因此probe构建从冷启动设`npu_enable=0`，普通probe-off构建恢复1，原mt76上游源文件不直接修改。

冷启动NPU RX禁用后external_users=0，保留成功。运行时显式 `modprobe mt7915e npu_enable=1` 后NPU offload返回不支持、WED被拒绝、external_users仍0。Wi-Fi驱动可继续以普通路径加载，不代表NPU接入成功。

另一个实测缺口是`stop`曾清除probe.isolated，但保留标志仍1。已修复为保留或probe任一隔离都阻止自动BIND；stop也保留isolated1。主机RED→GREEN及设备重试均覆盖了这一行为。

### 13.4 后续准入门槛

已提交固定CPU输出探针`bind_cpu`，只对已隔离保留域内的固定WAN元组和`0x2c84`安装短时CPU输出规则，将目的端口改为4790；没有LAN输出动作、任意元组或寄存器参数。四GDM TX门控及全DMA quarantine保持到重启，规则在同步有限窗口结束时清零并读回，失败停PPE。必须同时观察CPU改写正例和物理同元组未改写负例，才能继续讨论LAN输出及生产反向NAT规则归属。

当前生产回程仍为Linux VXLAN解封装、软件反向NAT及转发，尚未实现生产回程PPE BIND；不能把UNB分表、保留标志或CPU输出探针编译成功报告成回程卸载完成。

### 13.5 CPU输出BIND同元组判别通过

固件`r43591-fff2a98041`，构建`fff2a980413c.z8ZfoCSB`退出0、8核，复用已准备内核；实际CT rootfs364包及Web/GPY211C/内核ABI检查通过。镜像SHA256为`511856c0b1cbaf0a24be1f5f265e2d516d2353d9416eaeba9053a1910d642d45`，新离机配置备份为`1739290ad2f551aa83196893a7daa41700d221d0fa291d5a9e798c0adb86de90`，板型、哈希、sysupgrade-T通过后默认保留配置刷入，30项配置哈希未变。

固定六帧学习后，在第二表`0x2c84`写入CPU输出BIND并逐字读回相等：原目的4789、新目的4790，ACT输出CDM2。随后2个CPU包实际返回`reason22`，目的4790且TTL从64减为63。同期物理LAN/WAN各8个完全相同IP/UDP元组入包，16/16保持目的4789，全部在第一表`0xc84`；CPU回包seq23/25与物理包seq24/26起交错，证明不是先关闭物理入口再比较。payload末字节仅用于标注输入来源，不参与授权。

BIND写入、读回及清除错误均0，清除后第二表无残留BIND；四个物理TX bitmap实测全部0，全DMA丢弃保持到自动重启。原始完整FOE、DMA记录和解析结果保存在`output/vxlan-return-domain/bind-trial-1/`。第一次启动脚本因DUT没有nohup而未执行，已改从.44持久SSH启动；失败尝试不计入通过次数。

以上通过的是固定CPU输出动作的授权域判别。下一步使用固定`nat_lan`实验把同元组目的IPv4地址反向改写到LAN客户端99.179，调用既有DSA出口准备函数，从真实邻居/FDB取得MAC及端口，只有限打开GDM1 TX，其余物理TX仍封闭；规则在有限窗口后清除并关闭GDM1，失败停PPE。真实Linux VXLAN解封装接入及通用conntrack归属仍未完成。

### 13.6 固定第二表DNAT和真实LAN出口通过

`1cfed75cb1e2.gor1bjgi`构建退出0，镜像SHA256为`d51a04b7c228be19cfa799bdbacb41a997ca2a0bce4971b45670e51d758f9826`；刷前新离机备份为`d1b1a701aea8532d89c8051bf308fc344563fdd4258632195032b8f7a0d3c705`。板型、镜像哈希及sysupgrade-T通过后默认保留配置刷入，运行`r43592-1cfed75cb1`，30项配置哈希一致。

`nat_lan`从br-lan真实邻居和FDB解析客户端MAC `bc:24:11:3e:7e:40`及DSA出口，再在第二表`0x2c84`安装固定规则：

```
orig 199.1:55237 → 199.100:4789
new  199.1:55237 → 99.179:4789
ib2 0003e624, data 007f0000, DSA etype 8010
```

规则写入和完整80字节读回相同，提交2个CPU包，.44 eth0实际捕获2/2：目的IPv4变为99.179，源MAC为br-lan、目的MAC为客户端，TTL63，IPv4校验和有效，payload仍为CPU标记。没有在CPU上执行该目的地址改写或Linux转发；动作由PPE规则完成并从DSA LAN实际输出。

同窗口物理LAN/WAN各8个同元组报文均在第一表`0xc84`、目的仍为199.100:4789，.44收到的DNAT包中没有物理来源标记。规则清除并读回成功，GDM1 TX随后重新关闭，设备按独立恢复流程重启，保留/WED隔离均恢复默认。原始DMA记录、FOE、.44 pcap和解析断言在`output/vxlan-return-domain/nat-trial-1/`及相邻pcap。

**边界：这证明CPU回注→第二表反向地址改写→真实LAN出口的硬件能力，尚不是实际VXLAN回程连接的卸载验收。** 输入是固定诊断内层帧，UDP校验和为0；尚未覆盖非零UDP校验和、TCP、MTU/分片、真实Linux VXLAN skb及长期连接。生产接入还需将内核批准的flow规则与VXLAN设备/VNI、conntrack/NAT动作和生命周期绑定，处理首包学习、规则撤销、邻居变化及软件回退。不能直接把固定探针扩展为任意skb回注接口。

### 13.7 最终恢复普通运行

最终probe-off镜像构建`e434c8b7d5a9.e5pgcTeo`退出0，SHA256为`c6b7103d687a031557ea41a23470532eba09185d87b56347c4793a4faa74ed2d`。刷前新离机备份SHA256为`c40ea4db65b3df8e7b7331a38a3c559744b67c20ac4f5dcea5cff328100912dc`，板型/镜像校验/`sysupgrade -T`通过，默认保留配置刷入。运行`r43593-e434c8b7d5`，30项配置哈希与最初相同。

可写诊断入口已不存在，probe=N，NPU RX恢复Y，parked/reserved/WED fence均0，PON和默认mq已恢复。GPY211C驱动绑定且carrier1，默认路由经199.1，DUT到网关及1.1.1.1各2/2；.44核对源99.179/首跳99.1后到外网3/3。Web根路径200，实际LuCI表单登录及认证后状态页均200。实验规则和TX隔离没有遗留；独立补丁及约束已提交推送。

本轮结束于保留域、CPU专属BIND和固定LAN DNAT硬件路径验证。尚未完成真实VXLAN连接的回程接入、通用flow/conntrack生命周期和长期稳定性验收，生产回程继续软件处理。


## 14. 真实 Linux VXLAN 回程接入（实验模式，2026-12-03）

本节更新第13节的历史状态。独立992及新增airoha overlay已接入真实Linux VXLAN解封装后的IPv4 UDP SNAT回程；仍须probe固件冷启动、park_pon和reserve_return，默认普通固件不会自动启用。原生action7解封装未启用，PON/WED/98K隔离仍适用。

### 14.1 数据路径和支持范围

出方向LAN客户端经软件首包、内核flowtable准入后，PPE0执行SNAT及IPv4 VXLAN封装。回方向外层收包、VXLAN查找和解封装仍经过CPU。私有NETDEV ingress在priority-1核对priority0的真实NFT flowtable回复项、引用的conntrack、虚拟设备/VNI和独立epoch；通过后复制完整内层skb，经CPU QDMA提交独占PPE1，由它执行反向NAT、TTL/校验和和DSA LAN输出。

首次学习仅提交一个副本，原报文由软件交付；DMA miss副本消费，不再交付LAN。只有pending候选、完整原报文验证和实际UNB键一致才能创建BIND，完整读回确认后才消费后续原skb。提交失败继续软件。硬件表不直接持有Linux flow指针；每次提交在RCU内重新查表，timeout/oif/CT均核对，成功时刷新flow timeout。删除表后不能仅凭IPS_OFFLOAD继续回注。

当前限制为单个静态nolearning IPv4 VTEP/VNI、default conntrack zone、已确认且seen-reply的UDP SNAT路由连接。非零UDP checksum在CPU完成验证；TCP、IPv6、分片、IPv4 options、GSO、非零mark、VLAN/桥接VXLAN、其他VNI和不兼容规则走软件。流缓存有8项上限；限制不等于芯片规格。

### 14.2 已取得的真实流量证据

测试源为.44的99.179，经99.1的vxsn237，SNAT为10.0.0.2，远端8.20的内层10.10.0.1:40002提供逐包UDP echo。输出端核对序号、长度、内容、源地址/端口、丢包和重复；从driver提交计数和真实PPE BIND联合判定卸载。

- d018版本512B的40秒500pps测试20000/20000、无重复/内容错误，并实际命中PPE回程路径。
- flowtable删除保留SNAT/策略：3000/3000，回程BIND撤销且软件继续；stop_return：3000/3000，并撤销相关原生出方向封装shadow。
- CT删除重建会撤销旧引用并重新按NAT端口学习；一次4000包测试丢1包，诊断固件另一轮500包测试丢19包。不能宣称CT删除无损，异步清理期间可能有短暂丢包。
- 1800B分片500/500和TCP反向约883Mbps均无回程PPE提交增量，验证软件回退；分片早期失败由VXLAN down/up后丢失手工/32路由导致，修正路由后重测。
- 同内层元组VNI238的8个有效报文由软件交付，237回程提交计数不变。删除237后hook移除，新建ifindex后重新准入，不复用旧lease。
- 979诊断固件删除LAN邻居时，epoch224→226，原BIND同步变为ffff/stale，随后引用回收；4000/4000、无重复/内容错误，ARP恢复后继续软件。未强制宣称自动重新卸载。

证据在.44的/root/vxlan-return-live/，归档后列出本仓库output路径。历史失败日志保留，不计作通过。

### 14.3 大报文首次学习的DMA分段

979诊断固件1200B payload冷学习800/800全部软件，learn1、bound0；DMA收到2个descriptor，最后一个长度218且内容为payload。完整以太帧1242字节对应1024+218；原hook对每个descriptor单独执行“IP total <= 本descriptor长度”而拒绝首段，尾段也没有Ethernet/IP头。512B payload对应554B单descriptor能BIND；同一已绑定流随后1200B800/800、提交增量800，排除了大包TX本身不能工作的解释。

5747修复只在消费的学习mirror头部使用pending的已验证原IP长度，要求IP total和UDP length精确一致、至少28字节头部、同候选/epoch/CT及实际UNB键。真实skb路径仍要求完整长度和UDP checksum，不把DMA尾段拼成转发报文。host新增分段头部正例及长度、端口、短头、UDP长度、分片负例，RED→GREEN，12项C可执行测试和6项Python通过。CCS窄驱动编译退出0，完整镜像及设备复测结果随后补记。


5747完整CCS构建退出0，镜像SHA256 `6bb9def17cb988ba8b57c3a933f3ad943c9b0ed4f0c33476b76c79bd384f1b44`，刷前离机备份 `7089a134df62331889ffef952bd9e2139ddc87863a2d7f7a1652fc61e7510318`。板型、SHA及sysupgrade-T通过，保留配置刷入后30项哈希一致。1200B冷学习800/800、BIND成功；启动后的网络事件撤销了该首轮lease，保留软件交付。等待ARP及启动事件稳定后，另起600秒1000pps测试，期间实际回程BIND和提交计数持续增长；LAN抓包8/8非零UDP校验和有效、TTL63、目标99.179:40001。

作者最终审查还发现退出时共享flow list在PPE锁外删除，可能与尚未注销的notifier或已进入的DMA reader并发。3b226b453f在锁内整体摘链后才于锁外释放CT/netdev引用。执行真实fini函数体的host测试在原实现触发共享链表锁断言，修复后12项C测试及7项Python通过。独立审查任务的传输多次仅送达记录字段，未获得独立审查结果；不能把作者审查报告成独立通过。


### 14.4 600秒实际卸载验收

5747固件在邻居与启动事件稳定后，以1200B payload、1000pps持续600秒，发送600000、接收600000，丢包0、重复0、内容/源元组错误0。driver回程sent从180增加到600177，增量599997；learn和bound各增加1，整个窗口第二表34b0反向NAT BIND与第一表360封装BIND持续存在，DMA计数保持4、hw_error/collision/reject为0。开始的3个回复由软件/学习交付，其余回程提交PPE。结束后idle清理撤销lease；stop_return后另测2000/2000软件交付。

这证明本次限定IPv4 UDP profile在10分钟、约9.6Mbps payload负载下稳定运行；没有验证24小时、线速或多租户规模。LAN侧8包pcap均为有效非零UDP校验和、TTL63和正确DNAT地址/端口。证据归档 `output/vxlan-return-live/device-evidence.tgz`，SHA256 `432707f7c7f619f481f6ba4ba53c8e17e05f3616bb8fdfda3dc3d1b3e68e2bfc`，解包记录在 `output/vxlan-return-live/evidence/vxlan-return-live/`，包含历史失败和本次正负例。


### 14.5 最终恢复及交付

最终普通镜像构建 `3b226b453f6d.OERqmMPT` 退出0，SHA256 `df4bc00a4ddf867f70df801c0ce0dcb13aeb121a49e16d9d0143c7112dc5783a`；真实CT rootfs364包、Web/LuCI、GPY211C与ABI校验通过。刷前新离机备份SHA256 `1d8903abf16c212d116f69b3f0f3441abdee053fa972a8db945d1b62bfd8e5a1`。板型、镜像SHA、sysupgrade-T通过，默认保留配置刷入后运行 `r43605-3b226b453f`，30项配置哈希一致。

probe=N、NPU RX=Y、return enabled0、parked/reserved/WED fence均0，PON恢复原配置，测试VXLAN设备和nft表已消失。GPY211C驱动绑定、WAN carrier1、默认路由经199.1；DUT到网关/1.1.1.1各2/2，.44确认99.179经99.1后外网3/3。Web根200；未认证LuCI状态页403为登录页，提交实际空密码登录后获得sysauth_http，认证Overview页面200且无登录表单。开发机的测试VXLAN接口、UDP echo和HTTP seed服务已移除。

交付的普通镜像保留实验代码，但回程实验默认关闭，不能与98K NPU RX同时直接开启。需专用probe固件和保留域前置条件。完成的是限定UDP profile的真实CPU解封装后PPE反向NAT/LAN输出，尚不等于原生硬件解封装、通用协议卸载或生产长期稳定性认证。
