#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
work=/data/tmp/ponwrt-vxlan/tests
mkdir -p "$work"
export TMPDIR="$work"
cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined,address -g \
 -Itests/vxlan/include -Itarget/linux/airoha/files/drivers/net/ethernet/airoha \
 tests/vxlan/test_format.c -o "$work/test-format"
"$work/test-format"

cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined,address -g \
 -Itests/vxlan/include -Itarget/linux/airoha/files/drivers/net/ethernet/airoha \
 tests/vxlan/test_rx.c -o "$work/test-rx"
"$work/test-rx"

cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined,address -g \
 -Itests/vxlan/include -Itarget/linux/airoha/files/drivers/net/ethernet/airoha \
 tests/vxlan/test_neigh.c -o "$work/test-neigh"
"$work/test-neigh"

cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined,address -g \
 -Itests/vxlan/include -Itarget/linux/airoha/files/drivers/net/ethernet/airoha \
 tests/vxlan/test_table.c -o "$work/test-table"
"$work/test-table"

cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined,address -g \
 -Itests/vxlan/include -Itarget/linux/airoha/files/drivers/net/ethernet/airoha \
 tests/vxlan/test_decap_rx.c -o "$work/test-decap-rx"
"$work/test-decap-rx"

for name in decap_format decap_state decap_quarantine reinject return_domain return_probe return_live tunnel_identity gre_format gre_probe; do
 cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined,address -g \
  -Itests/vxlan/include -Itarget/linux/airoha/files/drivers/net/ethernet/airoha \
  "tests/vxlan/test_$name.c" -o "$work/test-$name"
 "$work/test-$name"
done
