# tun-gso-lab

这个程序用于局域网验证 TUN 用户态路径。它创建 `IFF_TUN|IFF_NO_PI` 设备，用 UDP 传输原始 IP frame，并输出收发包数和字节数。它不配置路由、不启用 NPU mailbox，也不产生 TUN checksum metadata。

在两台 Linux 主机上运行服务端和客户端。两端都需要 root 或 `CAP_NET_ADMIN`。

```sh
# 服务端
./tun-gso-lab -listen :4430 -key 3132333435363738 -seconds 30

# 客户端
./tun-gso-lab -connect 192.168.99.179:4430 -key 3132333435363738 -seconds 30
```

程序打印 TUN 设备名。验证时为两端设备配置独立 `/30` 地址，再从一端经 TUN 地址运行 `iperf3`。同时记录 `top -H`、`/proc/net/dev`、TUN `ethtool -k` 和物理出口 PPE BIND。测试后删除临时 TUN 设备和路由。

```sh
GOCACHE=/data/tmp/ponwrt-tun-gso/gocache \
GOPATH=/data/tmp/ponwrt-tun-gso/gopath \
go test ./...
```
