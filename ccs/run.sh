#!/usr/bin/env bash
set -euo pipefail

root=/data/app/ponwrt-zn504-hg5585f
cache=/data/tmp/ponwrt-zn504-hg5585f
branch=master
repo=https://github.com/bingbaga/ponwrt-ZN504-HG5585F
mkdir -p "$root"/{src,output} "$cache"/{tmp,dl,ccache,go-cache,go-mod}
cd "$root"
exec 9>.build.lock
flock -n 9 || { echo "A CCS build is already running" >&2; exit 1; }

if [[ ! -d checkout/.git ]]; then
    git clone --branch "$branch" --single-branch "$repo" checkout
fi
[[ $(git -C checkout remote get-url origin) == "$repo" ]]
[[ $(git -C checkout branch --show-current) == "$branch" ]]
[[ -z $(git -C checkout status --porcelain -uno) ]]
git -C checkout pull --ff-only origin "$branch"
[[ $(git -C checkout rev-parse HEAD) == $(git -C checkout rev-parse "origin/$branch") ]]
exec bash checkout/ccs/build.sh
