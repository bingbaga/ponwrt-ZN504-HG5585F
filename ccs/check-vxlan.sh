#!/usr/bin/env bash
# Compile the additive extension in the existing prepared kernel, without clean/prepare.
set -euo pipefail
root=/data/app/ponwrt-zn504-hg5585f
cache=/data/tmp/ponwrt-zn504-hg5585f
checkout="$root/checkout"
krel=build_dir/target-aarch64_cortex-a53_musl/linux-airoha_an7581/linux-6.18.60
kdir="$root/src/$krel"
pdir=drivers/net/ethernet/airoha
patch_name=992-net-airoha-add-opt-in-vxlan-encapsulation.patch
input="$checkout/target/linux/airoha/patches-6.18/$patch_name"
mkdir -p "$cache/tmp"
exec 9>"$root/.build.lock"
flock -n 9 || { echo 'A CCS build is already running' >&2; exit 1; }
[[ -z $(git -C "$checkout" status --porcelain -uno) ]]
[[ -f $kdir/.config && -f $kdir/$pdir/airoha_ppe.c ]]
grep -qx 'CONFIG_ARM64=y' "$kdir/.config"
# The prepared workspace must match this patch's baseline; validate every hunk.
stage=$(mktemp -d "$cache/tmp/vxlan-check.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
mkdir -p "$stage/$pdir"
cp "$kdir/$pdir/airoha_eth.h" "$kdir/$pdir/airoha_eth.c" \
    "$kdir/$pdir/airoha_ppe.c" "$kdir/$pdir/airoha_wed.h" \
    "$kdir/$pdir/airoha_wed.c" "$stage/$pdir/"
# Upstream 996 follows the private hook and changes its call context. Unwind
# that tracked patch first, then restore the same upstream patch after992.
compat="$root/src/target/linux/airoha/patches-6.18/996-net-airoha-fix-ipv6-wed-and-bridge-smac.patch"
if [[ -f $compat ]]; then
    cmp "$compat" "$checkout/target/linux/airoha/patches-6.18/${compat##*/}"
    python3 "$checkout/ccs/reverse-private-patch.py" "$stage" "$compat"
fi
previous="$cache/tmp/vxlan-applied.patch"
if [[ -f $previous ]]; then
    python3 "$checkout/ccs/reverse-private-patch.py" "$stage" "$previous"
fi
patch --batch --fuzz=0 -p1 -d "$stage" -i "$input"
if [[ -f $compat ]]; then
    patch --batch --fuzz=0 -p1 -d "$stage" -i "$compat"
fi
# Only the private hook files are updated, after exact patching of a copy.
rsync -rc "$stage/$pdir/" "$kdir/$pdir/"
rsync -rc "$checkout/target/linux/airoha/files/$pdir/" "$kdir/$pdir/"
mkdir -p "$root/src/target/linux/airoha/files/$pdir"
rsync -rc "$checkout/target/linux/airoha/files/$pdir/" "$root/src/target/linux/airoha/files/$pdir/"
cp "$input" "$root/src/target/linux/airoha/patches-6.18/$patch_name"
cp "$input" "$previous"
export SOURCE_REVISION=$(git -C "$checkout" rev-parse HEAD)
export BUILD_OUTPUT="${SOURCE_REVISION:0:12}.vxlan-$(date -u +%Y%m%dT%H%M%SZ)"
run="$root/output/$BUILD_OUTPUT"
mkdir -p "$run"
printf '%s\n' "$SOURCE_REVISION" > "$run/source-revision"
cp "$root/src/.config" "$run/openwrt.config"
cp "$kdir/.config" "$run/kernel.config"
cp "$input" "$run/hooks.patch"
sha256sum "$kdir/$pdir/"airoha_vxlan*.h "$kdir/$pdir/airoha_ppe.c" "$kdir/$pdir/airoha_eth.h" > "$run/source.sha256"
docker image inspect ponwrt-hg5585f-ct-builder:local --format '{{.Id}}' > "$run/builder-image"
compose=(docker compose --project-directory "$root" -f "$checkout/ccs/compose.yaml")
set +e
"${compose[@]}" run --rm --no-deps --entrypoint bash ponwrt-zn504-hg5585f -lc '
set -euo pipefail
export STAGING_DIR=/workspace/src/staging_dir/target-aarch64_cortex-a53_musl
export CCACHE_DIR=/data/tmp/ponwrt-zn504-hg5585f/ccache
export TMPDIR=/data/tmp/ponwrt-zn504-hg5585f/tmp
# Use OpenWrt kernel flags: a direct kernel make with different KCFLAGS or
# compiler spelling invalidates .cmd files on the next complete image build.
export SOURCE_DATE_EPOCH=$(cat /workspace/src/version.date)
export VXLAN_CHECK_JOBS=$(nproc)
export PATH=/workspace/src/staging_dir/host/bin:/workspace/src/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.4.0_musl/bin:$PATH
printf "CPUs: %s\n" "$(nproc)"
cat /sys/fs/cgroup/cpu.max
make -C target/linux/airoha TOPDIR=/workspace/src TARGET_BUILD=1 -j"$(nproc)" \
 --eval '\''vxlan-driver-check:;export MAKEFLAGS=; $(KERNEL_MAKE) -j$(VXLAN_CHECK_JOBS) drivers/net/ethernet/airoha/'\'' \
 vxlan-driver-check
' 2>&1 | tee "$run/build.log"
status=${PIPESTATUS[0]}
set -e
printf '%s\n' "$status" > "$run/build.exit"
if [[ $status == 0 ]]; then
    sha256sum "$kdir/$pdir/airoha_ppe.o" "$kdir/$pdir/built-in.a" > "$run/artifacts.sha256"
    (cd "$kdir" && sha256sum "$pdir/airoha_eth.h" "$pdir/airoha_eth.c" \
        "$pdir/airoha_ppe.c" "$pdir/airoha_wed.h" "$pdir/airoha_wed.c" \
        .config) > "$cache/tmp/vxlan-prepared.sha256"
fi
printf 'VXLAN driver check: %s (exit %s)\n' "$run" "$status"
exit "$status"
