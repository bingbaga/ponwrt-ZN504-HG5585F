# GRE/IPIP 原生封装 REA 分析

2026-12-04继续先前回程NAT工作。用户明确授权直接复用CCS Docker；本轮通过SSH-MCP在既有`rea`容器运行REA6.8.0/Ghidra12.1.4 CLI，已实际取得新的REA Evidence，不再以本客户端缺失MCP工具作为分析阻塞。没有重建/重启共享容器，没有改99.1配置或刷机。

## 样本与复现

- hw_nat.ko：`89c0abc88f666a3fdae5eb467d855a1b92396bb6a9907fd69fe9dbb4e175dc53`。
- fe_core.ko：`4312c066abf1d565f7104f96bb4c146bf2200203cef48ab77a62448ea310ae1c`。

样本已在`/data/app/rea/samples`，分别核对CCS宿主与容器内SHA一致。输入使用容器路径`/workspace/samples/actions-openwrt-an758x/89c0abc88f666a3f-lib_modules_hw_nat.ko`和`/workspace/samples/factory5585/4312c066abf1d565-lib_modules_fe_core.ko`。示例：

```sh
docker exec -e TMPDIR=/workspace/tmp rea rea decompile \
  /workspace/samples/actions-openwrt-an758x/89c0abc88f666a3f-lib_modules_hw_nat.ko \
  --procedure FUN_00140d30 --provider ghidra --format json
```

输出保存在CCS项目`output/gre-ipip-rea/`，本地同名output目录包含完整JSON、派生pseudo.c和`evidence-index.json`。临时日志只在项目专属scratch目录。`--procedure`接受原厂符号或已确认地址；CLI返回的Evidence包括样本digest和provider，不能仅用进程启动作为分析成功。

## GRE 已确认的模板生成和动作

`PpeUpdateGRETunnel_swtable(0x142830)`调用`FUN_00140d30(0x140d30)`。后者param2为0时生成封装模板，param3区分三层GRE与包含Ethernet的二层GRE。新反编译与逐指令输出交叉核对：

| 项目 | 观察结果 |
| --- | --- |
| 三层GRE低16位 | 0x2600，指令0x140d84直接装载 |
| 二层GRE低16位 | 0x1260，指令0x140f28直接装载 |
| 三层、无VLAN/PPPoE、初始清零的控制字 | 0x02002600；不能替换为VXLAN的0x82101245 |
| MAC | 3个连续word打包DMAC/SMAC，与既有模板writer相同 |
| word5 | TTL高8位、TOS次8位、IPv4地址折叠和低16位 |
| word6 | IPv4 ID高16位；低16位保留为0 |
| word7/8 | 外层IPv4源/目的地址 |
| GRE key/checksum/sequence | 该生成路径没有写入可验证的key或扩展头；第一版拒绝这些选项 |

`FUN_00152630`的原厂字段打印进一步确认MAC、TTL/TOS、ID、SIP/DIP及GRE/VXLAN/UDP扩展区域的位置。打印名不能代替芯片语义验证；例如0x02000000保留为观察到的原厂固定值，不擅自解释成某个使能位。

`PpeParseGreTunnelInfo`区分GRE协议0x0800与0x6558，对应L3 IPv4和透明Ethernet载荷。其前进指针为4字节，尚无可靠依据证明能支持GRE可选key/sequence/checksum头。观察到封装路径设置`DAT_0019ece0=...|0x10060|index<<17`，特定厂商上下文分支设置`...|0x10070|index<<17`。结合`PpeSetTunnel_Info`可确认前者action6、后者action7，IPv4 FOE动作区位于0x22，enable/index位于0x28。不能仅凭action7存在就放行硬件解封装，现有物理入口和租户隔离门槛继续适用。

`fe_set_tunnel_info`将4个数据word写到0xbfb52080..8c，再用0xbfb5207c提交index/bank并等待完成位。这与当前驱动的5-bank模板writer相符。该函数返回值没有向调用者传播超时，开源后端必须继续检查提交/读回失败并停用相关槽。

## IPIP 的证据边界

新读取的`PpeParseL4V4Info`对47明确调用GRE解析、对41调用6rd解析、UDP子分支调用VXLAN/L2TP解析；在这条IPv4解析函数内没有看到protocol4调用原生IPIP模板生成。其普通协议处理还依赖`_ip_proto_chk`，所以不能仅凭“IPIP报文能经过PPE/外层三元组”断言实现了内层NAT和IPIP封装。

这个结果只描述本次模块及已检查路径，不能证明芯片不具备IPIP封装能力。尚缺精确IPIP模板控制字、外层protocol4选择、长度/校验和合成方式及实机输出证据。尤其不能把猜测的0x2000或0x2200直接用于自动BIND。

## CPU 路径与可落地范围

`PpeIsGreOffloadPacket`只检查CPU reason0x16；`ecnt_offload_gre_tunnel_offload`仍调用GRE fast-up hook、修剪skb、选DstPort并调用netdev发送。这些符号不能证明整个GRE路径绕过CPU。

本轮新增`airoha_vxlan_gre_format.h`，只提供原厂证据覆盖的无key三层IPv4 GRE离线编码器。它未连接规则准入、模板MMIO或自动BIND。host测试先因缺少编码器失败，随后验证固定黄金word、地址折叠和、MAC字节序，以及key/flags/TTL继承/TOS/无效地址或MAC的拒绝；14项C可执行测试和7项Python通过。这证明编码与已恢复格式相符，不是硬件发包验收。

下一阶段已有明确入口：用专用probe镜像，在保留域和有界规则窗口内将这个GRE模板与现有FOE action6关联，捕获实际外层protocol47、flags0/proto0800、地址、TTL、长度、checksum与内层SNAT，并对物理入口同元组做负例；清除规则和模板后读回，最后保留配置恢复普通镜像。GRE key扩展和IPIP分别保持软件，直到取得独立模板/实机证据。

## 核心 Evidence

| Evidence | 操作 |
| --- | --- |
| ev_05602fe9d04d3d689b8cb28b95f9e465886384cea56e3211c7002cde5abc71b9 | GRE更新入口 |
| ev_ba0a4751807cd67997c74e77535e315d5717ccecce80dd0f0fb047b27f9c92fa | GRE模板生成 |
| ev_0d50d8f6927c9789a31b962dbbfdc33f5709cbc0be7f931230f58d145ccfb3e4 | GRE生成逐指令交叉核对 |
| ev_a30e213c3e261787229a07dba6e9a345d9b03e5807ed1a0f81967e24199590df | GRE解析和action6/7分支 |
| ev_32cc7daf9836218468d53cae1c6fa78c171d75e518ffccbd883d160ca4d21135 | FOE动作写入 |
| ev_fe00f84f73ce7266aeb3d421c76e63ac79683cce229aba817ce98c87512e58bc | 原厂模板字段布局 |
| ev_08b0a242fcf323559c57b972d60de49393025acda948d7b53f80b5f76205699e | IPv4协议解析边界 |
| ev_ae8a12ade64745c7d5505f2ecaf3a1ecd3e44581833d5723cb16055311935692 | FE模板提交寄存器 |
| ev_4852ed2ce83efd65f3800ea106158bb02fd7a18f704faa978f23690999c4b5cc | GRE强制CPU处理 |


## 2026-12-04 固定 GRE 原生硬件探针实测

独立overlay新增boot-probe-only的`gre_lan IFINDEX`，复用原有保留域与all-DMA quarantine。它要求六个CPU学习记录、实际第二表UNB固定键、真实LAN邻居/DSA出口，使用私有slot32和五bank逐字读回，然后提交action6及固定SNAT；仅打开GDM1 TX，发送两个固定CPU帧，窗口结束关闭TX、清除/读回FOE，再释放并读零模板。没有通用skb回注或自动GRE准入。

代码提交2a85f3ea87首先在CCS发现旧forward declaration参数数目不匹配，8e74a5c30c修正后窄编译退出0。独立只读审查发现同一已修复问题，无额外Critical/Important。15项C执行测试、7项Python通过。probe完整构建`8e74a5c30c31.sLks81Ae`退出0，SHA256 `393e06f28881ec1198689ed9b632c0c7152f342081d39bfa538983ae33fffee4`，实际CT rootfs372包、Web/GPY211C/内核ABI校验通过。新离机备份 `e98b1384b6ca08f1b812d34cb2d0d1e3ba142ce3ba738ec1e8fd809d49c8e8fb`；板型/SHA/sysupgrade-T通过后默认保留配置刷入，30项配置哈希未变。

两轮实验每轮都在.44的eth0实际捕获2/2硬件生成GRE报文：

| 字段 | 实际报文 |
| --- | --- |
| 外层Ethernet | br-lan MAC → .44 MAC |
| 外层IPv4 | 192.168.99.1 → 192.168.99.179，TTL64、protocol47、长度74、checksum正确 |
| GRE | flags0、protocol0x0800 |
| 内层IPv4 | 原199.1的源地址被SNAT为10.30.0.2，目标仍199.100，TTL63、长度50、checksum正确 |
| UDP | 55237→4789，原零checksum保留，payload仍固定CPU标记 |

两帧输入都是没有GRE头的固定64字节Ethernet/IPv4/UDP帧；CPU发送wrapper只提交到保留PPE1，没有在软件中创建GRE/IP外层或SNAT。结合已写入及读回一致的FOE action6、slot32模板和真实pcap，这证明该限定组合的GRE封装及SNAT由PPE/FE执行。

第一轮物理LAN8包通过，.44管理侧WAN sender缺少到199.100的管理网路由，没有取得WAN实际入包证据，不能计WAN负例通过。第二轮临时添加.44的单host管理路由经8.1；先在DUT lan1抓到实际`199.1:55237→199.100:4789`，再冷重启后的相同探针复测。第二轮实际RX记录确认LAN8+WAN8完全相同内层五元组均保持源199.1/目标199.100，进入第一表0xc84，未继承第二表0x2c84的SNAT/GRE动作；LAN和WAN标记逐包交错，BIND窗口内有效。GRE输出仅2个CPU标记，无物理标记泄漏。

两轮FOE写入/读回一致，template_error、bind_error、FOE remove_error与template remove_error均0。清理后无BIND，所有物理TX重新关闭，quarantine/保留域不在线释放，独立看门狗重启恢复。第二轮SSH在隔离窗口超时是预期控制通道现象，不能把SSH255当成GRE发包失败。

原始证据 `output/gre-native-probe/device-evidence.tgz`，SHA256 `5ac568bdb2f0c5c39c1b95efd66a7f8dcfb625e7fd9be651c1f1f24e3276fce6`；包含首轮缺失WAN负例和第二轮完整记录。`trial2-analysis.json`核对GRE报文，`trial2-isolation.json`核对16个物理输入与FOE清理。

边界：这是固定无key IPv4 GRE、零UDP checksum、短帧、CPU可信入口的硬件封装/SNAT验证。不是普通LAN实际GRE连接的自动卸载，也未验证大报文/PMTU、非零UDP checksum、TCP、key/sequence/checksum扩展或长期运行。后续真实驱动准入仍需把L3 GRE netdev、路由/MTU、flow/CT生命周期与物理学习键绑定；IPIP原生格式保持待证，不从此次GRE成功类推。


### 本轮最终恢复

probe-off普通构建`8e74a5c30c31.CbEYexGQ`退出0，镜像SHA256 `1881ac767334516d24a3dafcea10dcccfc4f6b4e8fea8ac39ce99b3c2226cbdb`。刷前新离机备份 `d8c2ef7836c31c0ee117621edc98b06fbbc1f9b89930195724c4ba514435cfd1`，板型/SHA/sysupgrade-T通过，默认保留配置刷入；运行r43612-8e74a5c30c，30项配置哈希一致。NPU RX=Y、probe=N、保留/PON停用/WED fence均0，GPY211C绑定且WAN carrier1、默认路由经199.1，网关2/2、.44源99.179经99.1外网3/3。

Web根200；实际空密码登录取得sysauth_http，认证Overview200且无登录表单。临时.44 WAN测试host路由已删除，开发机HTTP seed和未使用的同步trigger服务已停止，DUT仅余常规fw4/dnsmasq表。probe代码保留但默认没有可写实验入口，普通GRE/IPIP仍沿用已有软件封装及显式实验回程PPE策略，未自动开启原生GRE绑定。
