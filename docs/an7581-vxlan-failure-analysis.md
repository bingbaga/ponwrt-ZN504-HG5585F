# HG5585F CT VXLAN 卸载失败定位

2026-12-02，在已刷入的 `r43390-26acac3085` 上重现并定位。结论：当前 `-95` 来自主机驱动对 DSA 入口的错误假设，发生在隧道参数解析和 FE 编程之前。本次同时发现 RX 绑定阶段存在同类端口/报文表示不一致；仅放开入口检查仍不足以完成卸载。

## 1. 已实机定位的第一处阻塞

测试保持原来的端点：PonWrt WAN `192.168.199.100` ↔ 开发机 `192.168.8.20`，VNI 237。`.44` 从 `192.168.99.179` 经 `192.168.99.1` 发流。使用独立 `inet vx237_lab` flowtable，包含 `lan4`、`lan1`、`vx237`，避免原 fw4 flowtable 未包含临时隧道设备造成的入口缺失。

在匹配当前固件的 CCS `vmlinux` / `airoha_ppe.o` 上反汇编，并使用 DWARF/addr2line 核对探针地址。实机函数基址与编译结果一致：`airoha_ppe_flow_offload_replace = ffffffc0806a316c`。探针只观察寄存器和返回值，没有修改函数或强制跳过安全检查。

捕获到的同一组下发事件：

```text
entry: odev="vx237"
iif: iif=7
idev: name="lan4"
gdm: valid=0
ret: ret=-95
```

对应源码 `airoha_vxlan_impl.h:448` 至 `453`：

```c
idev = dev_get_by_index_rcu(&init_net, meta.key->ingress_ifindex);
valid_ingress = idev &&
    airoha_is_valid_gdm_dev(ppe->eth, netdev_priv(idev));
...
if (!valid_ingress || !rtnl_trylock())
    return -EOPNOTSUPP;
```

`lan4` 是接在 Airoha `eth0` 上的 DSA 用户端口。`airoha_is_valid_gdm_dev()` 遍历的是 `eth->ports[*]->devs[*]` 的 GDM 私有对象，DSA 端口的私有对象不会匹配。因此这不是随机 RTNL 竞争：检查 GDM 的实际返回值已经是 0，逻辑短路后不会调用 `rtnl_trylock()`。

当前错误码 `-95` 即 `-EOPNOTSUPP`。解析阶段入口探针和 `airoha_vxlan_write` 探针均没有命中。该请求没有走到 FDB/underlay 查询、槽位分配、FE 表下发或 FOE 隧道绑定，不能将此错误归因于硬件表格式、mailbox 超时或 98K 固件拒绝命令。

探针地址相对于该版本函数的偏移：`+0x494` 为确认 VXLAN 出口后的入口，`+0xae0` 为调用 `dev_get_by_index_rcu()` 前的 ifindex，`+0xae4` 为返回的设备指针，`+0xaf8` 为 GDM 检查返回值，`+0xb04` 为成功获取 RTNL 后的解析阶段。偏移只适用于这个已核对的构建，禁止在其他版本直接复用。

## 2. RX 绑定还存在第二处不一致

对 `airoha_ppe_check_skb()` 的实机探针捕获到：

```text
rx: dev="eth0" ifindex=2
```

同一条规则的 ingress metadata 则是 DSA `lan4`，ifindex 7。这是两个处理阶段对同一物理接入的不同表示：规则生成时已经经过 DSA；驱动 RX 学习点仍在 DSA 协议处理之前。

当前 `airoha_vxlan_rx_match()` 第 89 行直接要求：

```c
skb->dev->ifindex == e->vxlan_ingress_ifindex
```

若只放开第一处入口检查并继续保存规则中的 ifindex 7，RX 阶段看到的 ifindex 2 仍然不相等，不能绑定。

此外，当前 RX matcher 仅接受 `skb->protocol == ETH_P_IP`，把 skb 数据起点直接作为 IPv4 头。Airoha RX 在 `eth_type_trans()` 之后、`napi_gro_receive()` 之前调用 PPE 学习函数；内核 `net/ethernet/eth.c` 的 `eth_type_trans()` 对 `netdev_uses_dsa(dev)` 返回 `ETH_P_XDSA`。因此这个阶段必须理解 DSA 标签/加速元数据，不能把 DSA 报文直接当成普通 IPv4 skb。

设备索引的不一致已由实机捕获；协议和报文布局问题由当前内核源代码确定。本次没有越过第一处拒绝来试绑硬件，也没有用有缺陷的规则证明第二处的具体运行返回值。

正确修复应保存逻辑入端口、实际 GDM/conduit 和 DSA 用户端口选择信息，并在 RX 学习时核对相同的入口身份。只把所有 LAN ifindex 都改成 eth0 会丢失端口隔离，不能作为修复。

## 3. 原厂备份与 REA 核对

本次从用户指定的 `/root/5585fbk/4.bin` 提取最小模块集到 `/data/tmp/ponwrt-vxlan-analysis/stock-root/`。该分区是 2024-06-04 的 LZMA SquashFS，SHA-256 为 `f997816365dff163c7b8d6f86a5b6b4d0c3d5efa70fa4702a80c23dbd9eac729`。提取模块与 CCS 已保留的 REA 样本逐字节摘要一致，复用了这些样本，避免重复上传整个分区。

| 模块 | SHA-256 |
| --- | --- |
| hw_nat.ko | `89c0abc88f666a3fdae5eb467d855a1b92396bb6a9907fd69fe9dbb4e175dc53` |
| fe_core.ko | `4312c066abf1d565f7104f96bb4c146bf2200203cef48ab77a62448ea310ae1c` |
| npu.ko | `78a6a5d61088e4c5b55681be2dfc0e531c4e17a29e8b07663b0da8d790d4fc37` |

本次在 CCS 的 REA/Ghidra 再次反编译 `InitVxlan()`、`ecnt_hwnat_npu_store_vxlan_hdr()`、`PpeSaveVxlanTxInfo()` 和 `PpeRestoreVxlanTxInfo()`；同时复核已有的表编码和 FE 提交 Evidence。当前客户端未直接提供 REA MCP 工具，本次执行的是 CCS 已安装 REA CLI，返回了实际 Evidence；没有把上传或普通 objdump 输出称为 REA 结果。

已核对的原厂路径：

1. `InitVxlan()` 注册 VXLAN newlink/dellink、报文识别和 TX 信息保存/恢复 hook，主机驱动本身参与隧道与路由上下文管理。
2. `PpeParseVXLANTunnelInfo()` 解析内层、选择动态槽 32–63 或专用固定槽，登记 FOE 会话。
3. `PpeSetTunnel_table_ToHW()` 依次提交 bank 4、0、1、2、3。
4. `fe_set_tunnel_info()` 写 FE 数据寄存器和表控制寄存器。`feChecConfigDone()` 明确在控制位 31 为 1 时报告完成。
5. `PpeSetTunnel_Info()` 把隧道使能、槽号和动作写入对应 FOE 字段。
6. `ecnt_hwnat_npu_store_vxlan_hdr()` 在 `GET_HIR(0) == 0x0e` 时直接跳过 VXLAN 模板 mailbox 下发。结合既有 AN7581 分支分析，该机型的实现重点是 FE/PPE 与主机接入，当前错误不要求先改写 98K。

原厂使用其私有 hook 和 skb/FOE 元数据；这并不等于支持现代 Linux 的 DSA 接口。可复用的是已验证的硬件编程语义，Linux 6.18 的入口归一化和生命周期仍需正确实现。

| REA 内容 | Evidence ID |
| --- | --- |
| 本次 InitVxlan | `ev_fa379437b7522f75883cfa1398a81f2b44d9124db00d45e4a5f7e613ccc8b312` |
| 本次跳过模板 mailbox 分支 | `ev_2fb8dc670500038ac5b6349b57b2ec6265097f3822c0155153ce0da4417ef5f1` |
| 本次保存 TX 上下文 | `ev_b2020da9c86004170b4c2c2f8e2fa3263cd6edbdc0f2c5bdae351ad5352444c3` |
| 本次恢复 TX 上下文 | `ev_970b0aebf75a6252f7d619a71c56d6069d152c139bf3f2eed621b79d73f809d7` |
| VXLAN 解析器 | `ev_c2e5d7f325bd84a2ef50c674032d1317d5e7864a7734775b81a6ed97e44c6cfd` |
| 五组下发顺序 | `ev_e9a20cb7b67b32f06b299b5ec41a3e1f9956a179ffd4a2084c6681fc1861727f` |
| FE 写寄存器 | `ev_ae8a12ade64745c7d5505f2ecaf3a1ecd3e44581833d5723cb16055311935692` |
| 完成位极性 | `ev_1e65c9166e777e06c5b2b750152a6b450a09f38ed7bcfd5ad465e81ff1181a98` |
| FOE 隧道字段 | `ev_32cc7daf9836218468d53cae1c6fa78c171d75e518ffccbd883d160ca4d21135` |

## 4. ZWRT 能借鉴的范围

本次参考固定提交 `cd51d25306c11592cf156e694842fce09dde6a57`，而非沿用上一会话的旧提交。

- [285-net-tunnel-forward-path.patch](https://github.com/fxfall/ZWRT/blob/cd51d25306c11592cf156e694842fce09dde6a57/target/linux/zte/patches-7.3/285-net-tunnel-forward-path.patch) 为 4in6、SIT/6rd、GRE、XFRM、WireGuard 等补充 forward-path 元数据。
- [319-netfilter-flowtable-tunnel-offload.patch](https://github.com/fxfall/ZWRT/blob/cd51d25306c11592cf156e694842fce09dde6a57/target/linux/zte/patches-7.3/319-netfilter-flowtable-tunnel-offload.patch) 管理内/外层路由和邻居、构造隧道规则。其新增硬件 `FLOW_ACTION_TUNNEL_ENCAP/DECAP` 分支明确要求 IPv6 外层加 IPIP 内层协议。
- [380-net-zx279133-fnoffload.patch](https://github.com/fxfall/ZWRT/blob/cd51d25306c11592cf156e694842fce09dde6a57/target/linux/zte/patches-7.3/380-net-zx279133-fnoffload.patch) 的后端明确限制 `fixed 40B IPv4-in-IPv6 only`。VXLAN 还需要 UDP、VNI 和内层以太网语义，该实现不能直接移植为 AN7581 VXLAN 后端。

以上三个关键补丁没有给出可直接套用的 VXLAN 硬件分支。这里的负面结论限于本次读取的补丁，不是宣称 ZWRT 全仓库或所有历史版本均无 VXLAN 能力。

可借鉴的重点是：先把逻辑接口、实际硬件端口、隧道端点、underlay 邻居和 MTU 整理为明确的路径，再由 SoC 后端检查能力、写硬件和回收。不能仅添加两个 TUNNEL action 分支，也不能把 ZTE NPPT 的字段当作 Airoha FE 字段。

## 5. 修复和验收顺序

1. 为 bridge/DSA 入端口建立明确解析，逻辑 lan4 与硬件 eth0/GDM 分开保存，保留 DSA 端口身份并校验 namespace、VLAN 和端口归属。
2. 同步修正 RX 学习点的 ifindex、DSA 协议/头偏移解析；测试不同 DSA 端口与不同 VNI 的隔离，避免只让单流成功。
3. 给 capability 拒绝分支增加明确原因或可查询计数，避免所有原因都折叠为同一句通用 extack。把本次路径作为集成测试；现有纯 C 测试覆盖格式/池，不覆盖 Linux DSA 接入。
4. 重测应依次拿到：规则接纳 → underlay/FDB 解析成功 → FE 表写入及读回 → 对应 FOE 隧道 BIND → 对端解封装收包及回收验证。当前尚未验证这条完整链。
5. 解封装和 IPv6 外层仍按既定边界留在软件；它们不是修好 DSA 接入后自动获得的能力。

本轮完成失败定位和参考分析，没有修改驱动以绕过校验，也没有重新刷机。复现使用的 VXLAN、路由、专用 flowtable、防火墙规则、iperf 服务和全部 `vxwhy` 探针已移除；配置哈希与刷前 30 项原值一致，Web 首页 HTTP 200，.44 经 PonWrt 的外网 ping 正常。设备继续运行 `r43390-26acac3085`。

原始实机 trace 和摘要位于本地 `output/vxlan-failure-analysis/`，REA 输出保留在 CCS REA 工作目录。运行产物和配置内容不提交 Git。
