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

# Match the Actions baseline before applying the CT-only build overrides.
./scripts/kconfig.pl + + configs/an7581.config configs/release.config \
    target/linux/airoha/hg5585f-ct/research.config |
    sed -E '/^(# )?CONFIG_TARGET_(DEVICE_)?airoha_an7581_DEVICE_/d; /^(# )?CONFIG_TARGET_DEVICE_PACKAGES_/d; /^(# )?CONFIG_(TARGET_ROOTFS_INITRAMFS|DEVEL|CCACHE|CCACHE_DIR|PACKAGE_honk|PACKAGE_luci-app-honk|PACKAGE_luci-i18n-honk-[^ =]*|PACKAGE_iwinfo|KERNEL_DEBUG_INFO|KERNEL_DEBUG_INFO_REDUCED|KERNEL_DEBUG_INFO_BTF|KERNEL_DEBUG_INFO_BTF_MODULES|KERNEL_MODULE_ALLOW_BTF_MISMATCH|KERNEL_KPROBES|KERNEL_BPF_EVENTS)(=| is not set)/d' > .config
printf '%s\n' \
    'CONFIG_TARGET_airoha=y' \
    'CONFIG_TARGET_airoha_an7581=y' \
    'CONFIG_TARGET_DEVICE_airoha_an7581_DEVICE_fiberhome_hg5585f-ct=y' \
    'CONFIG_TARGET_ROOTFS_SQUASHFS=y' \
    '# CONFIG_TARGET_ROOTFS_INITRAMFS is not set' \
    'CONFIG_DEVEL=y' \
    'CONFIG_CCACHE=y' \
    "CONFIG_CCACHE_DIR=\"$cache/ccache\"" \
    '# CONFIG_PACKAGE_honk is not set' \
    '# CONFIG_PACKAGE_luci-app-honk is not set' \
    '# CONFIG_PACKAGE_luci-i18n-honk-zh-cn is not set' \
    '# CONFIG_PACKAGE_iwinfo is not set' >> .config
# The wifi/offload-fixes branch ships these RV32 corrections as explicit
# opt-ins. Enable the complete dependency chain for the CT test image.
printf '%s\n' \
    'CONFIG_AIROHA_MT7916_TDMA_LENGTH_GUARD=y' \
    'CONFIG_AIROHA_MT7916_PIPELINE_ORDER=y' \
    'CONFIG_AIROHA_MT7916_TDMA_ENQUEUE_LOCK=y' >> .config
printf '%s\n' \
    'CONFIG_KERNEL_DEBUG_INFO=y' \
    '# CONFIG_KERNEL_DEBUG_INFO_REDUCED is not set' \
    'CONFIG_KERNEL_DEBUG_INFO_BTF=y' \
    'CONFIG_KERNEL_DEBUG_INFO_BTF_MODULES=y' \
    'CONFIG_KERNEL_MODULE_ALLOW_BTF_MISMATCH=y' \
    'CONFIG_KERNEL_KPROBES=y' \
    'CONFIG_KERNEL_BPF_EVENTS=y' >> .config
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
