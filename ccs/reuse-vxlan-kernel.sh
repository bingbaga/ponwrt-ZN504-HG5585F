#!/usr/bin/env bash
# Confirm the exact private delta was already applied by check-vxlan.sh.
# Only then acknowledge OpenWrt's changed prepare-input stamp; keep Kbuild
# responsible for rebuilding every object that actually depends on the delta.
set -euo pipefail
root=/workspace/src
cache=/data/tmp/ponwrt-zn504-hg5585f
kdir="$root/build_dir/target-aarch64_cortex-a53_musl/linux-airoha_an7581/linux-6.18.60"
driver=drivers/net/ethernet/airoha
patch_name=992-net-airoha-add-opt-in-vxlan-encapsulation.patch
cd "$root"
[[ -f "$kdir/.config" && -f "$kdir/$driver/airoha_ppe.o" ]]
grep -qx 'CONFIG_ARM64=y' "$kdir/.config"
grep -qx 'CONFIG_TARGET_airoha_an7581=y' .config
cmp "target/linux/airoha/patches-6.18/$patch_name" "$cache/tmp/vxlan-applied.patch"
for input in target/linux/airoha/files/"$driver"/airoha_vxlan*.h target/linux/airoha/files/"$driver"/airoha_return*.h; do
    cmp "$input" "$kdir/$driver/${input##*/}"
done
# check-vxlan.sh writes this fingerprint only after exact reverse/apply and
# successful compilation. It binds the prepared hook files to that check.
(cd "$kdir" && sha256sum -c "$cache/tmp/vxlan-prepared.sha256")
make -s -C target/linux/airoha TOPDIR="$root" TARGET_BUILD=1 \
    --eval 'ack-vxlan-prepare:;@touch "$(STAMP_PREPARED)" "$(STAMP_PREPARED)_check"; $(call find_md5,$(KERNEL_FILE_DEPENDS),-x "*/.dep_*") > "$(LINUX_DIR)/.dep_files"; echo "Reused prepared kernel: $(STAMP_PREPARED)"' \
    ack-vxlan-prepare
