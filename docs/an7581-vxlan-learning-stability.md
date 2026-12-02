# VXLAN learning 修复、软件回退与持续卸载验证

2026-12-02。本轮从 origin/master 快进到 `be49cc608f`，在独立 Airoha overlay 与 `992-net-airoha-add-opt-in-vxlan-encapsulation.patch` 中修复邻居更新过度失效，并定位前次 learning 测试失败的实际网络原因。没有修改上游 VXLAN 核心代码、98K 固件或生产网络配置。

## Learning 失败的根因与修复

实验路径：`.44/192.168.99.179 → 99.1 → 199.100 → RouterOS → 本机8.20`，VNI237，overlay198.18.237.1/30↔.2/30，MTU1450。发流前已分别核对 .44 首跳99.1、本机首跳8.1与路由器 WAN 默认网关199.1。

复现时的路由器 lan1 抓包显示：

```text
199.100:55000 -> 8.20:4789
199.1:55000 -> 199.100:4789    inner source MAC e6:07:ee:0c:09:51
199.100:55000 -> 199.1:4789    learned unicast return
```

Linux `vxlan_set_mac()` 从收到的外层源地址取学习值，`vxlan_snoop()` 将它与内层源 MAC 关联。因此 `e6:07:ee:0c:09:51 dst 192.168.199.1` 是对实际 NAT 后报文的正常学习，不是 NPU 把 FDB 写错。原来的单向55000→4789不能沿这个返回 UDP 五元组使用原先的 NAT 映射。

两端改用固定4789→4789，命令为 `srcport 4789 4790 dstport 4789`。Linux 源端口范围是半开区间，实际固定4789。保留 learning 后恢复通信，抓包与 FDB 确认回程使用 NAT 后端点；后续映射也曾保留原8.20地址，两种已观察到的地址模式都完成了测试。没有修改 RouterOS 规则，因而不能声称已独立审计其具体 NAT 配置。一般部署应优先使用无 NAT 的可路由 underlay 或明确的 NAT 豁免；本修复是当前实验室映射条件下的可验证配置，不承诺任意 NAT、端口转换、连接过期或多 VTEP 情况。

未通过的旧 learning 负例保留在前次报告，不改写为成功。新的实验说明已更新为4789对称端口；没有禁止动态学习、强行改写动态 FDB 或全局钉死对端 MAC。

## 独立扩展修复

基线还复现了第二个问题：仅新增一个无关 `br-lan` 邻居192.168.99.250，正在转发的隧道 BIND 就被撤销。原 notifier 对所有邻居更新全量清理，使吞吐继续但长期卸载比例下降。

现在为隧道保存外层下一跳的 ifindex、IPv4地址和 MAC。无关设备/下一跳变化以及 MAC 不变的 NUD 更新保留 BIND；真实依赖失效、死亡或 MAC 变化仍同步清理。所有匹配地址族事件推进 epoch，拒绝与 attach 交错的旧快照。FIB/FDB/netdevice/redirect 仍采用保守失效，inner VXLAN 设备上的邻居仍保守检查。

独立审查还发现 netfilter 生成 L2 action 到驱动开始记录 epoch 之前的窗口。已增加 translated inner route 实时邻居复核，比较有效状态与 action MAC，拒绝旧 MAC；内外层 IPv4 via IPv6 下一跳均暂不支持。强制 VXLAN 输出的路由查询使用 `FLOWI_FLAG_ANYSRC` 允许转发源。`ip rule iif` 等依赖原始入接口的策略路由不在本次验收范围，需要转发路径等价的路由快照后再支持。

新增生产 helper `airoha_vxlan_neigh.h` 与回归测试覆盖无关邻居、相同 MAC、实际下一跳失效/MAC变化、内层邻居失效、过期 action MAC 和 IPv6 下一跳拒绝。补充内核 `current` 宏环境用例以捕获命名冲突。ASan/UBSan三套主机测试、Python2项测试通过；最终源完整 CCS 编译通过。独立审查发现已处理，未跳过安全校验来强开卸载。

## 固件与保留配置

安装版本 `r43404-e6e43b88e0`，Linux6.18.60。CCS最终构建 `output/e6e43b88e048.lAcIUsaG/` 退出0，8核心、持久工具链/下载/ccache，按 Actions 合并生成 .config，CT-only/noHonk，检查实际 rootfs Web/LuCI、VXLAN 与 MaxLinear GPY211C 驱动。

镜像45,879,604字节，SHA256：

```text
73fdd3cc6323b965bf5e818ff087da237a595a5b646226e53a3978ae2a420f09
```

核对板型、镜像哈希和 `sysupgrade -T`，先导出配置到 .44，再默认保留设置 `sysupgrade <image>`。备份 `.44:/data/tmp/ponwrt-vxlan-stability/preflash-e6.tgz`，SHA256 `6596d7661959749a19ad4179d6c3cb33cc3770e182fb4dbee4d4ee592a6d1ba0`。刷后30项配置哈希一致。升级日志的关闭会话/ubus断连后，已用新版本启动及配置核验确认刷入结果。

## 软件回退与依赖事件验收

最终固件上两端对称端口，路由器 learning 始终启用的独立测试：

| 项目 | 接收结果 |
| --- | --- |
| TCP60秒 | 734.76Mbps |
| UDP100Mbps、20秒、1200字节 | 99.995Mbps，208340包，0丢包 |

整个测量 templates=0、rx_match=0、无对应 tunnel BIND，reject_route随请求增长；对端正常接收。conntrack HW_OFFLOAD标记不作为隧道硬件成功判断，它可能来自单个方向或别的后端。

随后切回 nolearning，删除临时接口上确切的动态 FDB，观察到 tunnel BIND。新增/删除无关 br-lan 邻居后，同一BIND保留、neigh_flushes不增加；把实际VXLAN邻居设为failed后，BIND及槽引用撤销，neigh_flushes增加1，恢复邻居后连接继续。该事件验收发生在长测之前。

## 持续测试

正式运行从19:23:21CST开始，完成20分钟TCP、10分钟UDP及60秒反向，每10秒记录 driver计数、关联BIND、模板槽、内存和VXLAN软件设备字节。保存191个快照，覆盖1913秒。

| 测试 | 接收结果 |
| --- | --- |
| TCP正向1200秒 | 906.46Mbps，135,970,947,072字节 |
| UDP300Mbps、600秒、1200字节 | 299.99Mbps，18,750,261包，丢389包（0.0020746%） |
| TCP反向60秒 | 896.39Mbps |

正向TCP同一`46653→5237`隧道FOE在119次连续采样中存在，覆盖1188秒，模板计数保持8；UDP同一`51077→5237`FOE在59次连续采样中存在，覆盖584秒，模板计数保持11。每次对应BIND时间戳不同，两个阶段槽32均保持1引用、无隔离。TCP这段采样的软件VXLAN发送字节只增加1008；UDP采样发送字节增加0，对端仍持续接收。对端UDP抓包验证外层199.100:4789→8.20:4789和VNI237。以上关联证据支持持续硬件封装，没有把阶段结束后的正常连接回收当作失效。

长测内neigh_events从90增至233，neigh_flushes始终为1（该1来自长测前的主动failed注入），没有新增邻居全表撤销。write_errors、bind_errors、fatal和controller_failed全程为0。内核日志仅新增抓包引起的lan1进入/退出混杂模式，无本轮新增崩溃或硬件错误。MemAvailable范围210468–225108kB，SUnreclaim45244–45696kB；这是有限时长的采样，不是长期内存泄漏排除证明。

UDP接收日志将389个丢包分布在158–159、259–260、414–415、450–451、455–456秒五个区间；总计另报告453个乱序包。未定位这些少量丢包/乱序发生在NPU、上游链路还是发收主机，不能宣称无损，也不能凭当前驱动零错误计数排除数据面丢包。该轮确认的是约30分钟正向持续绑定与转发，未覆盖24小时、多VTEP、VNI重叠、表耗尽、MTU/ECN全部边界或生产稳定性认证。

测试后删除两端vx237、主机overlay返回路由、独立nft flowtable及两条带vx237-stability注释的临时转发规则；停止专用iperf服务和采样进程。30项配置哈希仍与刷前一致。LuCI表单登录/概览均HTTP200，GPY211C/carrier/default route正常，双频AP启用，.44经eth0/99.1访问外网3/3成功。临时测试隧道未保留。

计数/表项是10秒采样，不代表逐包证明。FE全部五组SRAM尚未独立读回；仅凭速率、模板或conntrack标记不宣称全包硬件转发。该范围仍为静态IPv4单播封装；解封装评估见[单独说明](an7581-vxlan-decap-assessment.md)。

本地镜像与构建记录：`output/hg5585f-ct-vxlan-stability-e6e43b88e0/`。原始pcap、JSON、依赖事件与持续采样：`output/vxlan-stability/`。产物及配置备份不提交Git。
