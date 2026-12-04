#!/usr/bin/env bash
set -euo pipefail
output=/workspace/output/$BUILD_OUTPUT
cache=/data/tmp/ponwrt-zn504-hg5585f
jobs=$(nproc)
export TMP="$TMPDIR" TEMP="$TMPDIR"
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=http.version GIT_CONFIG_VALUE_0=HTTP/1.1
printf '%s\n' "$SOURCE_REVISION" > "$output/source-revision"
printf 'Building with %s jobs\n' "$jobs"
gcc --version | sed -n '1p'
pahole --version
[[ -d dl ]] || ln -s "$cache/dl" dl

if [[ ! -d feeds || ! -d package/feeds ]] || ! cmp -s feeds.conf.default "$cache/feeds.conf.last"; then
    ./scripts/feeds update -a
    ./scripts/feeds install -a
    cp feeds.conf.default "$cache/feeds.conf.last"
fi
bash ./scripts/customize.sh
for feed in feeds/*/.git; do
    name=${feed%/.git}
    printf '%s %s\n' "${name##*/}" "$(git -C "$name" rev-parse HEAD)"
done > "$output/feed-revisions"
printf '%s\n' \
    'supervisor-go=7be7998729bd09ad57a0307cf54703587dae80a0' \
    'airoha-status=35f02a46fe65797b71e1ef3a3f4ce186b7c6a18e' \
    'luci-theme-material3=38397ed978b0f9ed2d82b73d52c9a7c6bbd023ad' > "$output/imported-package-revisions"

./scripts/merge-ct-config.sh . .config
printf '%s\n' \
    'CONFIG_KERNEL_DEBUG_INFO=y' \
    '# CONFIG_KERNEL_DEBUG_INFO_REDUCED is not set' \
    'CONFIG_KERNEL_DEBUG_INFO_BTF=y' \
    'CONFIG_KERNEL_DEBUG_INFO_BTF_MODULES=y' \
    'CONFIG_KERNEL_MODULE_ALLOW_BTF_MISMATCH=y' \
    'CONFIG_KERNEL_KPROBES=y' \
    'CONFIG_KERNEL_BPF_EVENTS=y' \
    'CONFIG_KERNEL_CGROUP_BPF=y' \
    'CONFIG_KERNEL_XDP_SOCKETS=y' >> .config
if [[ ${VXLAN_LAB_TEST:-0} == 1 ]]; then
    python3 ccs/vxlan-lab-profile.py .
    cp target/linux/airoha/dts/an7581-fiberhome-hg5585f-ct.dts "$output/lab.dts"
    printf '%s\n' 'VXLAN_LAB_TEST=1' "VXLAN_DECAP_PROBE=${VXLAN_DECAP_PROBE:-0}" > "$output/build-profile"
fi
make defconfig
if [[ ${VXLAN_LAB_TEST:-0} == 1 ]]; then
    for package in kmod-vxlan vxlan ip-full; do
        grep -Fx "CONFIG_PACKAGE_$package=y" .config
    done
fi
grep -Fx 'CONFIG_TARGET_DEVICE_airoha_an7581_DEVICE_fiberhome_hg5585f-ct=y' .config
grep -Fx 'CONFIG_TARGET_PER_DEVICE_ROOTFS=y' .config
[[ $(grep -Ec '^CONFIG_TARGET_(DEVICE_)?airoha_an7581_DEVICE_[^=]*=y$' .config) == 1 ]]
if grep -Eq '^CONFIG_PACKAGE_(honk|luci-app-honk|luci-i18n-honk-[^=]*)=[ym]$' .config; then
    exit 1
fi
for package in luci-app-airoha-npu supervisord luci-theme-argon luci-theme-material3 kmod-gre kmod-gre6 kmod-ipip kmod-vxlan kmod-wireguard kmod-veth kmod-sched-bpf kmod-xdp-sockets-diag luci-proto-vxlan luci-proto-wireguard wireguard-tools tinc xl2tpd eoip; do
    grep -Fx "CONFIG_PACKAGE_$package=y" .config
done
for package in luci-app-ddns luci-app-rtp2httpd tailscale luci-app-tailscale-community; do
    ! grep -Eq "^CONFIG_PACKAGE_$package=[ym]$" .config
done
cp .config "$output/resolved.config"
if [[ ${VXLAN_REUSE_PREPARED:-0} == 1 ]]; then
    bash ccs/reuse-vxlan-kernel.sh | tee "$output/kernel-reuse.log"
fi
make download -j"$jobs"
make -j"$jobs" V=s

# Per-device manifests can survive from older revisions. Derive inventory from
# the APK database in the actual CT rootfs and verify its kernel ABI instead.
args=()
[[ ${VXLAN_LAB_TEST:-0} == 1 ]] && args+=(--lab)
python3 ccs/collect-ct.py . "$output" "${args[@]}"
(cd "$output" && sha256sum -c SHA256SUMS)
