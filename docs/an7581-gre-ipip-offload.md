# GRE/IPIP 与 PPE NAT 实现状态

代码以独立overlay接入既有992，不修改上游GRE/IPIP/netfilter实现。06ab4459f2把真实CPU解封装后的IPv4 UDP SNAT回复接入独占PPE1；f582b1448c补齐Linux默认IPIP protocol0准入。普通PPE NAT沿用现有驱动，不引入第二套连接跟踪或自动绑定。

## 当前路径

GRE/IPIP出方向仍由CPU完成隧道封装和本轮测试的SNAT；回方向Linux进行外层接收及解封装，再由引用的实际NFT flowtable、conntrack、隧道netdev、local/remote、GRE输入/输出key、link与epoch联合准入。PPE1执行回复的反向NAT、TTL、校验和和DSA LAN输出。L3 skb没有Ethernet头，只有私有副本添加以已解析LAN身份构造的shim，不能复用不存在的MAC头。

仅支持默认zone、IPv4 UDP SNAT回复和单个静态隧道独占域。collect_md、通配端点、GRE checksum/sequence选项、FOU/GUE、其他协议、非零mark、GSO和分片等继续软件。TCP回复卸载和原生硬件封装/解封装未实现。IPIP协议模式0可被Linux用于不同payload；私有路径仍逐包拒绝所有非IPv4/UDP，因此只把0/4视作本profile等价。

## 已取得证据

- 普通NAT：.44源99.179，明确SO_BINDTODEVICE=eth0，首跳99.1，到8.20:40012。3000/3000，0丢失/重复/内容错误。PPE出向1ba0 BIND把99.179:40011改为199.100:40011，回向b30 BIND把199.100:40011还原99.179:40011，conntrack显示HW_OFFLOAD。初次未绑定测试接口选了管理eth1，已保留失败日志并排除该轮证据。
- GRE key237：1200B、500pps、120秒60000/60000，0丢失/重复/内容错误，回程sent增加59998，真实第二表31b0 BIND和非零UDP checksum/TTL63/LAN输出抓包一致。出向第一表960仍UNB，不能称原生GRE封装卸载。
- 相同内层元组、GRE key238另一个设备：8个有效报文走软件，fw4计数8，key237的sent61094保持不变、lease仍237，.44实际捕获8个正确反向NAT/UDP校验和报文。
- 空闲5秒后候选回收，已有软件flowtable仍可处理同连接；后续60秒60000/60000的软件回退不计为硬件持续测试。显式重建flowtable/CT后才开始上述真正120秒硬件测试。
- IPIP初轮800/800软件；设备默认显示ipip any，内核parms.iph.protocol为0，原先严格等于4导致拒绝。已用协议准入helper的RED→GREEN补齐，13项C测试和7项Python通过、CCS窄编译退出0。新镜像设备复测结果见下文。

## 原生封装剩余证据

保存的原厂REA导出明确覆盖VXLAN模板编码，GRE另有PpeUpdateGRETunnel_swtable/PpeParseGreTunnelInfo入口；不能把VXLAN控制字直接用于GRE/IPIP。当前会话未暴露REA MCP工具，需恢复客户端连接后才能继续通过CCS共享REA取得准确模板/FOE字段，并进行有边界的报文验证。已有return NAT不代表这一部分已完成。


## IPIP 实机验收与审查

f582b1448c实验构建 `f582b1448c94.Swdb0nmT` 退出0，SHA256 `368f5172f65622e13af5596ac2bc8146268ae13ec13e5e5ed1b3e95583b9f9fd`。新离机配置备份 `3a34b39ba2e8b4d46f85e18a0e817db77bc9b0e440406ac64b2dfe499ffa348a`，板型/SHA/sysupgrade-T通过后保留配置刷入，30项配置哈希一致。

IPIP默认any模式的IPv4 UDP在120秒、500pps、1200B测试60000/60000，0丢失/重复/内容错误；sent59998，learn1、bound1，实际PPE1的31b0 BIND目标从10.30.0.2:40001改为99.179:40001。LAN抓包非零UDP checksum正确、TTL63；外层实际IP protocol4，CPU封装仍存在。非硬件出向第一表960仍UNB，不计作出向卸载。

不同IPIP remote99.253的同内层元组8包经另一netdev走软件，已准入remote99.254的sent60296保持不变，fw4实际计数8，LAN抓包确认8包正确DNAT。删除真实flowtable时先观察live BIND，再撤表，回程BIND清除，20秒4000/4000继续软件，0丢失/重复/内容错误。

独立只读审查覆盖1b3358432a..f582b1448c，未发现Critical/Important问题；报告 `output/gre-ipip/independent-review.md`。审查未独立复跑硬件测试，不等于生产就绪认证。13项C可执行测试和7项Python测试再次通过。

设备证据归档 `output/gre-ipip/device-evidence.tgz`，SHA256 `3425c932f98ac08349e1bd05ebe981de469cf84e9c1c39680e2e73f616d06326`。包括失败/软件轮次，不能把它们混入硬件通过计数。


## 普通运行恢复与 NAT 复测

最终普通固件 `f582b1448c94.mrHCzyz0` 构建退出0，SHA256 `ff341c0ca2e5bcebf216466c479dcc95e457778e4267f7cfd73a1ed4c54559ab`，CT实际rootfs372包，内核ABI `6.18.60~2e63b30412634c24c57fed7ad3fd2b30-r1`；Web/LuCI/GPY211C检查通过，另逐文件确认ip_gre.ko、ipip.ko、gre.ko与两个netifd proto脚本。刷前新离机备份SHA256 `d6192f1f0d38a230b143555e78e5fad9115565d9b2863e309628c23b8bfa7f20`。板型/镜像SHA/sysupgrade-T通过，默认保留配置刷入，运行r43608-f582b1448c，30项配置哈希一致。

probe=N、NPU RX=Y、parked/reserved/WED fence均0、PON恢复。GPY211C已绑定且WAN carrier1，默认经199.1，网关2/2；.44确认源99.179经99.1外网3/3。Web根200，实际空密码登录获得sysauth_http，认证Overview200且无登录表单。测试namespace、macvlan、echo服务、隧道及nft测试规则均已移除。

另在普通固件复测WAN DNAT：开发机8.20经8.1访问199.100:40022，RouterOS转发时源变199.1:40021；DUT目的改为99.179:40023。4000/4000、0丢失/重复/内容错误，PPE1bf4为入向DNAT BIND，9f4为回复源地址/端口还原BIND，conntrack HW_OFFLOAD。首轮测试规则因链名dnat为nft保留词而加载失败，4000包未收到；修正为pre_test并清理旧CT后重测，失败轮次不计入通过。最终临时DNAT规则已撤销。

普通NAT不依赖本轮实验开关；GRE/IPIP回复PPE路径需要专用probe镜像与独占域，普通固件保持关闭。GRE/IPIP原生硬件封装/解封装仍未补齐，当前客户端REA配置存在但工具未加载，需要重连MCP客户端后继续CCS REA分析。已完成部分是CPU解封装后PPE回复NAT/转发，并非隧道两方向完全硬件化。


## 2026-12-04 REA恢复更新

已按用户要求直接通过CCS既有Docker中的REA CLI继续，取得新的Ghidra Evidence；前文“客户端未加载工具”的阻塞已解除。已恢复无key三层GRE模板生成/FOE action6格式并实现未接入MMIO的离线编码器。IPIP原生模板仍缺证据。详见[原生封装分析](an7581-gre-ipip-native-assessment.md)。本次未刷机，普通固件状态不受影响。
