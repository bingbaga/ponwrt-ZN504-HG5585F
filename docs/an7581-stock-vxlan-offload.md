# HG5585F 原厂 AN7581 VXLAN 硬件卸载

分析对象是 HG5585F 原厂 ARM64 主机模块和 PonWrt 打包的 MT7916 98K RV32 固件。以下结论来自 CCS 上的 REA/Ghidra 静态分析。当前证据覆盖主机驱动的建表、绑定、动态回收和寄存器读回入口。实机硬件命中及复位后的表项状态仍待读回验证。

## 报文触发、下发与绑定

1. `InitVxlan()` 注册 VXLAN newlink/dellink hook。创建接口时，`ecnt_hook_vxlan_newlink()` 将 VNI 和设备指针登记到 `g_vxlan_link`，最多 20 项。检测报文和下发硬件表项发生在转发路径。
2. `PpeTxHandler()` 在 `ppe_check_start_to_bind()` 通过后调用 `PpeParseLayerInfo()`。外层 IPv4 和 IPv6 的 L4 解析分支均在 `GET_HIR() == 0x0e` 时识别 UDP 目的端口 4789，并调用 `PpeParseVXLANTunnelInfo()`。
3. `PpeParseVXLANTunnelInfo()` 跳过 UDP 和 VXLAN 头并解析内层 L2/L3/L4。动态路径调用 `FUN_001400c0(1)`，在槽 32 至 63 查找匹配项，随后才查找空槽。解析器把选中的索引带入流解析结果，并按同一索引登记 FOE 会话。软件表共有 64 项，每项 `0x58` 字节。
4. `PpeSetTunnel_table_ToHW()` 按 4、0、1、2、3 的顺序提交五组数据。每组通过 `__ECNT_HOOK(0x13, 0, ...)` 发送命令 `0x8a`，由 `fe_core.ko` 的 `fe_api_set_tunnel_cfg()` 转交给 `fe_set_tunnel_info()`。后者依序写 `0xbfb5208c`、`0xbfb52088`、`0xbfb52084`、`0xbfb52080`，再向 `0xbfb5207c` 写入 `((slot & 0x3f) << 8) | ((bank & 7) << 16) | 0x11` 并等待位 31。底层超时会打印日志，函数仍返回 0。
5. `PpeSetForcePortInfo()` 调用 `PpeSetTunnel_Info()`，把隧道使能和 6 位槽号写入 FOE。已识别的表型使用条目字节偏移 `0x28` 的位 6 和位 5:0，另外的隧道动作字段随表型写到 `0x22` 或 `0x3e`。通过 `isValidPpeEntry()` 后，`PpeSetEntryBind()` 提交绑定状态。

## 动态槽与固定槽的生命周期

- **动态槽 32 至 63。** 后续隧道解析调用 `ppe_update_tunnel_session_list()`。它用 `hwnat_check_entry_is_bind()` 检查每个关联 FOE 索引，移除已失效的会话。链表为空时，`PpeClearTunnel_table_ToHW()` 使用该索引清零五组硬件数据，并重置软件槽和链表。这个回收路径由后续解析触发。
- **固定槽 1、4。** `PpeParseVXLANTunnelInfo()` 的 `0x7298` 分支按外层地址族选择槽 1 或 4，软件有效位为零时才写硬件，随后登记会话。动态扫描从 32 开始。现有 `hw_nat.ko` 中，清表函数唯一的直接调用重定位位于动态回收函数。已核对的 `ecnt_hook_vxlan_dellink()` 只清掉 VNI 和设备登记，`CleanVxlan()` 负责撤销 hook，`ecnt_hwnat_entry_init()` 清空并初始化软件表。以上路径均未给出自动清除固定硬件槽的证据。
- **手动读回与写入。** FE 的 `/proc/tc3162/fe_tunneltable` 处理器支持按槽读回和写入指定组。读回和写入均使用 6 位槽号，覆盖槽 1 和 4。该入口位于 FE，关联的 FOE 和软件会话状态由主机驱动另行管理。FE 核心复位代码也已定位，但复位寄存器写入本身无法证明隧道表 SRAM 会被清零或保留。

## IPv6 外层及 98K 固件的证据边界

原厂 IPv6 UDP 解析器能进入同一个 VXLAN 表项构造函数。IPv6 外层分支计算 IPv6 预校验值，调用 `find_and_update_wan_ip6_table()`，编码目的 IPv6 地址和相关字段，然后走与 IPv4 相同的 FE 提交接口。FE 的表项读回函数也有 IPv4、IPv6 格式字段。现有样本证明驱动具备 IPv6 外层规则构造与下发路径。实机是否完成双向封装、解封装，以及固定槽是否由复位回收，仍需在原厂环境关联 FE 表项读回、FOE 状态和收发抓包。

98K 固件的 `0x84000896` 使用 UDF 1 至 20 插入固定 50 字节模板，UDF 21 至 40 跳过固定 50 字节外层头，并提供超 MTU 的内层 IPv4 分片分支。原厂 `ecnt_hwnat_npu_store_vxlan_hdr()` 在 `GET_HIR(0) == 0x0e` 时跳过此类模板的 mailbox 下发。AN7581 的主机侧证据指向 FE 隧道表与 FOE 索引绑定。

## 样本与 REA 证据

原厂模块在 CCS 的 `/workspace/samples/actions-openwrt-an758x-factory5585/`。固件分析容器为 `/workspace/samples/ponwrt-zn504-hg5585f/d74aa2f81214fda2-98k-rv32-ghidra.elf`。ELF 头仅用于导入 Ghidra，代码和数据载荷保持原样。

| 样本 | SHA-256 |
| --- | --- |
| `89c0abc88f666a3f-hw_nat.ko` | `89c0abc88f666a3fdae5eb467d855a1b92396bb6a9907fd69fe9dbb4e175dc53` |
| `4312c066abf1d565-lib_modules_fe_core.ko` | `4312c066abf1d565f7104f96bb4c146bf2200203cef48ab77a62448ea310ae1c` |
| `en7581_MT7916_npu_rv32.bin` | `d74aa2f81214fda24725529a6000bb05c22c2da6f40dfd63f0c20ef067db08af` |
| `en7581_MT7916_npu_data.bin` | `11013d492120f406586413bad2689305f2713da2f0ebdde21feaf03fc93b0e3a` |

| 范围 | REA Evidence ID |
| --- | --- |
| L4 端口识别及 TX 绑定顺序 | `ev_0905f9b5e2e22754b309fdb1b003973012734b747b3355c73faa352d8453c3ad` |
| VXLAN 解析、IPv4/IPv6 表项构造与命令下发 | `ev_090a832872fc1e81a7b7419b13f7fce15e816c53b82da356fc415bcd1d3835be` |
| FOE 隧道字段、mailbox 和硬件清表 | `ev_6147a67858b129280854390486f62a7886fb4378aec125946774c731a93f8316` |
| 动态回收和 VXLAN dellink | `ev_6e74a51570d69d61e10fe1f676a04b0ce45988f3c70f2a05b4777aeccd28f3e9` |
| 主机初始化及动态槽查找 | `ev_464a128b1d6a55c244d553fe3167e4941806b8eb4a5120e2bdf7408b396d22c8` |
| VXLAN hook、固定槽及模块清理 | `ev_5166327eeb2b794132daccb676346686df8800348070c6079889d366c0f684bb` |
| FE 命令分派、寄存器提交与手动入口 | `ev_20c36d81b8b24752af3d08ec6c953a1d044b60843161525b499b841343071b50` |
| FE 读回与核心复位 | `ev_8ac9d1e443f0bb8182131e8c879901a4baac046ba7da5003ae201ff517e47ed0` |
| 98K 固件 VXLAN 数据面 | `ev_6098a52b03bcdb0dd7b86f610e0f34f47bc3264ea041f4503a4de3a96f64af17` |
