# AN7581 TUN 实验记录

## 结论

本项目不保留 HG5585F 的 TUN 内核 overlay。`tools/tun-gso-lab` 作为局域网测试工具保留，普通 TUN 路径继续使用上游 Linux 6.18 实现。

## 已知约束

- 当前 Linux 6.18 `tun.c` 已有基础 `ndo_xdp_xmit`、NAPI 和 zerocopy 条件，但普通 `/dev/net/tun` `read/write` 流量不经过 XDP frame 合并路径。
- 物理 Airoha 网卡有 checksum、TSO 和 QDMA/PPE 快转能力，TUN 用户态路径仍在 CPU。
- 未发现可在不改变普通 TUN ABI 的前提下落地的批量 read、零拷贝或 NPU DMA 优化。
- 测试程序参考 `github.com/taoso/utun` 的 TUN 加 UDP 模型，只用于局域网验证，不作为固件运行时依赖。

## 保留的测试工具

`tools/tun-gso-lab` 创建 `IFF_TUN|IFF_NO_PI` 设备，使用 UDP 传输原始 IP frame。它不启用 NPU mailbox，不产生 TUN checksum metadata，也不代表 PPE 或 NPU 卸载能力。

在 PonWrt `99.1` 上运行上游 `tun.ko` 和 ARM64 工具，双向实测约 158–174 Mbit/s。该结果包含用户态 UDP 转发开销。

## 验证

- `go test ./tools/tun-gso-lab/...`
- `go vet ./tools/tun-gso-lab/...`
- `go test -race ./tools/tun-gso-lab/...`
- PonWrt `99.1` 与 `.44` 之间使用独立 `/30` TUN 地址进行双向 iperf3 测试，测试结束删除临时 TUN、地址和路由。
- 不启用 TUN XDP overlay、NPU mailbox、98K firmware 或硬件 checksum producer。
