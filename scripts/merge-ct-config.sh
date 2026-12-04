#!/usr/bin/env bash
set -euo pipefail

top=${1:-.}
out=${2:-.config}
cd "$top"

./scripts/kconfig.pl + + \
    configs/an7581.config \
    configs/release.config \
    target/linux/airoha/hg5585f-ct/research.config |
    sed -E '/^(# )?CONFIG_TARGET_(DEVICE_)?airoha_an7581_DEVICE_/d; /^(# )?CONFIG_TARGET_DEVICE_PACKAGES_/d; /^(# )?CONFIG_(TARGET_ROOTFS_INITRAMFS|DEVEL|CCACHE|CCACHE_DIR|PACKAGE_honk|PACKAGE_luci-app-honk|PACKAGE_luci-i18n-honk-[^ =]*|PACKAGE_iwinfo|PACKAGE_luci-app-ddns|PACKAGE_ddns-scripts[^ =]*|PACKAGE_(rtp2httpd|luci-app-rtp2httpd|luci-i18n-rtp2httpd-[^ =]*)|PACKAGE_(tailscale|luci-app-tailscale-community|luci-i18n-tailscale-community-[^ =]*)|KERNEL_DEBUG_INFO|KERNEL_DEBUG_INFO_REDUCED|KERNEL_DEBUG_INFO_BTF|KERNEL_DEBUG_INFO_BTF_MODULES|KERNEL_MODULE_ALLOW_BTF_MISMATCH|KERNEL_KPROBES|KERNEL_BPF_EVENTS|KERNEL_CGROUP_BPF|KERNEL_XDP_SOCKETS)(=| is not set)/d' > "$out"

cat >> "$out" <<'CONFIG'
CONFIG_TARGET_airoha=y
CONFIG_TARGET_airoha_an7581=y
CONFIG_TARGET_DEVICE_airoha_an7581_DEVICE_fiberhome_hg5585f-ct=y
CONFIG_TARGET_ROOTFS_SQUASHFS=y
# CONFIG_TARGET_ROOTFS_INITRAMFS is not set
CONFIG_DEVEL=y
CONFIG_CCACHE=y
CONFIG_PACKAGE_kmod-nf-conntrack-bridge=y
CONFIG_PACKAGE_kmod-nf-flow=y
CONFIG_PACKAGE_kmod-nft-bridge=y
CONFIG_PACKAGE_kmod-nft-offload=y
CONFIG_PACKAGE_kmod-nf-tproxy=y
CONFIG_PACKAGE_kmod-nft-tproxy=y
CONFIG_PACKAGE_kmod-nft-socket=y
CONFIG_PACKAGE_kmod-ipt-tproxy=y
CONFIG_PACKAGE_iptables-mod-tproxy=y
CONFIG_PACKAGE_kmod-sched-bpf=y
CONFIG_PACKAGE_kmod-xdp-sockets-diag=y
CONFIG_PACKAGE_kmod-gre=y
CONFIG_PACKAGE_kmod-gre6=y
CONFIG_PACKAGE_kmod-ipip=y
CONFIG_PACKAGE_kmod-ip6-tunnel=y
CONFIG_PACKAGE_kmod-sit=y
CONFIG_PACKAGE_gre=y
CONFIG_PACKAGE_kmod-veth=y
CONFIG_PACKAGE_kmod-vxlan=y
CONFIG_PACKAGE_kmod-wireguard=y
CONFIG_PACKAGE_luci-proto-vxlan=y
CONFIG_PACKAGE_luci-proto-wireguard=y
CONFIG_PACKAGE_wireguard-tools=y
CONFIG_PACKAGE_tinc=y
CONFIG_PACKAGE_xl2tpd=y
CONFIG_PACKAGE_eoip=y
CONFIG_PACKAGE_supervisord=y
CONFIG_PACKAGE_luci-app-airoha-npu=y
CONFIG_PACKAGE_luci-theme-argon=y
CONFIG_PACKAGE_luci-theme-material3=y
CONFIG_KERNEL_XDP_SOCKETS=y
CONFIG_KERNEL_BPF_EVENTS=y
CONFIG_KERNEL_CGROUP_BPF=y
CONFIG_KERNEL_DEBUG_INFO=y
# CONFIG_KERNEL_DEBUG_INFO_REDUCED is not set
CONFIG_KERNEL_DEBUG_INFO_BTF=y
CONFIG_KERNEL_DEBUG_INFO_BTF_MODULES=y
CONFIG_KERNEL_MODULE_ALLOW_BTF_MISMATCH=y
CONFIG_KERNEL_KPROBES=y
CONFIG_AIROHA_MT7916_TDMA_LENGTH_GUARD=y
CONFIG_AIROHA_MT7916_PIPELINE_ORDER=y
CONFIG_AIROHA_MT7916_TDMA_ENQUEUE_LOCK=y
# CONFIG_PACKAGE_luci-app-ddns is not set
# CONFIG_PACKAGE_ddns-scripts is not set
# CONFIG_PACKAGE_ddns-scripts-services is not set
# CONFIG_PACKAGE_rtp2httpd is not set
# CONFIG_PACKAGE_luci-app-rtp2httpd is not set
# CONFIG_PACKAGE_luci-i18n-rtp2httpd-zh-cn is not set
# CONFIG_PACKAGE_tailscale is not set
# CONFIG_PACKAGE_luci-app-tailscale-community is not set
# CONFIG_PACKAGE_luci-i18n-tailscale-community-zh-cn is not set
# CONFIG_PACKAGE_honk is not set
# CONFIG_PACKAGE_luci-app-honk is not set
# CONFIG_PACKAGE_luci-i18n-honk-zh-cn is not set
CONFIG

printf '%s\n' "CONFIG_CCACHE_DIR=\"/data/tmp/ponwrt-zn504-hg5585f/ccache\"" >> "$out"
