# AN7581 TUN GSO/XDP 优化设计

## 目标

为 HG5585F 增加一个独立的 Linux TUN 优化补丁和一个 Go 局域网验证工具。优化只作用于 `IFF_TUN` 用户态读取路径，默认不启用 AN7581 NPU 直灌、98K mailbox 或硬件 checksum metadata 生产。

## 已知约束

- 当前 Linux 6.18 `tun.c` 已有基础 `ndo_xdp_xmit`，ZWRT 的 511 行补丁针对另一版本并且缺少 `tun_xdp_xmit()` 定义，不能整份套用。
- 物理 Airoha 网卡有 checksum、TSO 和 QDMA/PPE 快转能力，TUN 用户态路径仍在 CPU。
- TUN GSO 优化必须保留普通 `kmod-tun` ABI，Mihomo、Sing-box 和 utun 风格 `/dev/net/tun` 使用不变。
- 测试程序参考 `github.com/taoso/utun` 的 TUN 加 UDP 模型。它只用于局域网验证，不作为固件运行时依赖。

## 方案

在 `target/linux/airoha/patches-6.18/997-net-tun-xdp-gso-overlay.patch` 中增加独立 patch。patch 基于当前 6.18.60 的 `tun.c` 上下文，增加 `TUN_XDP_META_CSUM_VALID_MAGIC`、TUN XDP TCP 元数据解析、连续 TCP frame 合并和 2048 队列深度。只接受完整 IPv4/IPv6 TCP 头、连续序号、兼容头字段和不分片数据。无法合并的 frame 继续使用普通 TUN 读取路径。

metadata 只透传已有 frame 中的 magic 并设置 virtio header 标志。没有任何代码产生这个 magic，NPU 直灌保持关闭。

在 `tools/tun-gso-lab` 添加 Go 命令。命令创建 `IFF_TUN|IFF_NO_PI` 设备，支持 `-listen`、`-connect`、`-key` 和 `-seconds`，在用户态用 XOR 作为局域网测试封装，输出 TUN 收发包数、字节数和平均吞吐。工具借鉴 utun 的 API，但使用标准库 ioctl，避免把第三方依赖放入固件。

## 验证

- 用 Go 单元测试覆盖 XOR 对称性、空 key 拒绝、IPv4/IPv6 frame 计数。
- 用 `go test ./tools/tun-gso-lab/...` 和 `go vet` 验证工具。
- 用 Linux 内核 `tun.c` patch context 检查和 CCS 的 `make target/linux/compile` 验证补丁可应用、可编译。
- 局域网两台主机分别运行 server/client，设置 `/32` TUN 地址，用 `iperf3` 测标准 TUN 与 overlay 内核的吞吐和 CPU。测试结束删除 TUN 设备。
- 只核对补丁默认没有 `airoha_npu_send_msg`、98K firmware、NPU producer 或启用参数，不刷写设备。
