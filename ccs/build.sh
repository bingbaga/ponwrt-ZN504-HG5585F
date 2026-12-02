#!/usr/bin/env bash
set -euo pipefail

cache=/data/tmp/ponwrt-zn504-hg5585f
stage=$(mktemp -d "$cache/tmp/source.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
export SOURCE_REVISION=$(git -C checkout rev-parse HEAD)
git -C checkout archive "$SOURCE_REVISION" | tar -x -C "$stage"
git -C checkout show -s --format=%ct HEAD > "$stage/version.date"
TOPDIR="$PWD/checkout" bash checkout/scripts/getver.sh > "$stage/version"

# Strip Honk from the CT rootfs overlay before syncing, so stable files retain their mtimes.
rm -f "$stage/files/usr/bin/sb-honk" "$stage/files/usr/libexec/honk-ppe-gate.sh"
sed -i '/^set firewall\.honk_ppe_gate/d; /^mkdir -p \/etc\/honk$/d; s@ /usr/libexec/honk-ppe-gate.sh@@g; s@"/usr/bin/honk" "/usr/bin/honk-core" "/etc/honk" "/etc/config/honk" @@g' "$stage/files/etc/uci-defaults/99-custom-settings"
sed -i '/honk/d' "$stage/files/etc/sysupgrade.conf"
sed -i '/^if \[ -d \/sys\/fs\/cgroup\/services\/honk \]; then$/,/^fi$/d' "$stage/files/usr/libexec/ponwrt-net-tuning.sh"

# Use the last synced revision to remove tracked paths deleted since that revision.
previous=$(cat .source-revision 2>/dev/null || true)
if [[ -z $previous && -f src/version ]]; then
    version=$(<src/version)
    previous=${version##*-}
fi
if [[ -n $previous && $previous != "$SOURCE_REVISION" ]]; then
    git -C checkout diff --no-renames --diff-filter=D --name-only -z "$previous" "$SOURCE_REVISION" > "$stage/.removed"
    while IFS= read -r -d '' path; do
        rm -f -- "src/$path"
    done < "$stage/.removed"
    rm "$stage/.removed"
fi
# git archive assigns commit time to every file. Compare contents without
# propagating those timestamps to files that are already identical.
rsync -rlpc --no-times "$stage/" src/
rm -f src/files/usr/bin/sb-honk src/files/usr/libexec/honk-ppe-gate.sh
printf '%s\n' "$SOURCE_REVISION" > .source-revision

run=$(mktemp -d "$PWD/output/${SOURCE_REVISION:0:12}.XXXXXXXX")
export BUILD_OUTPUT=${run##*/}
printf 'Build output %s\n' "$run"
compose=(docker compose --project-directory "$PWD" -f checkout/ccs/compose.yaml)
"${compose[@]}" config -q
"${compose[@]}" build 2>&1 | tee "$run/compose-build.log"
docker image inspect ponwrt-hg5585f-ct-builder:local --format '{{.Id}}' > "$run/builder-image"
set +e
"${compose[@]}" up --no-build --abort-on-container-exit --exit-code-from ponwrt-zn504-hg5585f 2>&1 | tee "$run/build.log"
status=${PIPESTATUS[0]}
printf '%s\n' "$status" > "$run/build.exit"
exit "$status"
