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

sed -E '/^CONFIG_PACKAGE_(honk|luci-app-honk|luci-i18n-honk-[^=]*|iwinfo)=/d' configs/release.config > .config
printf '%s\n' \
    'CONFIG_TARGET_airoha=y' \
    'CONFIG_TARGET_airoha_an7581=y' \
    'CONFIG_TARGET_airoha_an7581_DEVICE_fiberhome_hg5585f-ct=y' \
    'CONFIG_TARGET_ROOTFS_SQUASHFS=y' \
    '# CONFIG_TARGET_ROOTFS_INITRAMFS is not set' \
    'CONFIG_DEVEL=y' \
    'CONFIG_CCACHE=y' \
    "CONFIG_CCACHE_DIR=\"$cache/ccache\"" \
    '# CONFIG_PACKAGE_honk is not set' \
    '# CONFIG_PACKAGE_luci-app-honk is not set' \
    '# CONFIG_PACKAGE_luci-i18n-honk-zh-cn is not set' \
    '# CONFIG_PACKAGE_iwinfo is not set' >> .config
make defconfig
grep -Fx 'CONFIG_TARGET_airoha_an7581_DEVICE_fiberhome_hg5585f-ct=y' .config
[[ $(grep -Ec '^CONFIG_TARGET_(DEVICE_)?[^=]*_DEVICE_[^=]*=y$' .config) == 1 ]]
if grep -Eq '^CONFIG_PACKAGE_(honk|luci-app-honk|luci-i18n-honk-[^=]*)=[ym]$' .config; then
    exit 1
fi
cp .config "$output/resolved.config"
make download -j"$jobs"
make -j"$jobs" V=s

target=bin/targets/airoha/an7581
firmware=$(python3 -c '
import json, sys
from pathlib import Path
p = json.loads(Path(sys.argv[1]).read_text())["profiles"]
assert set(p) == {"fiberhome_hg5585f-ct"}
image, = p["fiberhome_hg5585f-ct"]["images"]
assert image["type"] == "sysupgrade"
print(image["name"])
' "$target/profiles.json")
manifest=${firmware%-squashfs-sysupgrade.itb}.manifest
for package in uhttpd uhttpd-mod-ubus uhttpd-mod-ucode luci-mod-status luci-mod-network luci-mod-system; do
    grep -q "^$package " "$target/$manifest"
done
if grep -Ei '^(honk|luci-app-honk|luci-i18n-honk[^ ]*) ' "$target/$manifest"; then
    exit 1
fi
(
    cd "$target"
    awk -v f="$firmware" '$2 == f || $2 == "*" f' sha256sums | sha256sum -c -
)
cp "$target/$firmware" "$target/$manifest" "$output/"
cd "$output"
sha256sum "$firmware" "$manifest" > SHA256SUMS
sha256sum -c SHA256SUMS
