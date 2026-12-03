#!/usr/bin/env python3
"""Generate opt-in lab image inputs in the CCS build workspace only."""
from pathlib import Path
import os
import subprocess
import sys

MARKER = '// CCS VXLAN lab profile (generated)'
APPEND = '''
// CCS VXLAN lab profile (generated)
/ {
    chosen {
        bootargs-append = " ubi.fm_autoconvert=1 airoha_eth.vxlan_encap=1";
    };
};
'''

def apply(root, decap=False):
    root = Path(root).resolve()
    config = root / '.config'
    merged = subprocess.run(
        ['perl', str(root / 'scripts/kconfig.pl'), '+', str(config),
         str(root / 'configs/vxlan-experimental.config')],
        check=True, capture_output=True, text=True).stdout
    dts = root / 'target/linux/airoha/dts/an7581-fiberhome-hg5585f-ct.dts'
    original = dts.read_text().split(MARKER, 1)[0].rstrip() + '\n'
    if 'FiberHome HG5585F CT' not in original:
        raise ValueError('VXLAN lab profile is restricted to HG5585F CT')
    # Never start a retained 98K NPU RX consumer in a decap probe boot.
    # Unload cannot establish DMA drain; the PPE reference fence must see 0.
    mt76 = root / 'package/kernel/mt76/Makefile'
    text = mt76.read_text()
    prefix = 'MODPARAMS.mt7915e:=wed_enable=Y npu_enable='
    matches = [line for line in text.splitlines() if prefix in line]
    if len(matches) != 1 or matches[0].strip() not in (prefix + '0', prefix + '1'):
        raise ValueError('unexpected mt7915e autoload parameter context')
    selected = matches[0].split(prefix, 1)[0] + prefix + ('0' if decap else '1')
    updated = text.replace(matches[0], selected, 1)
    if updated != text:
        mt76.write_text(updated)
    config.write_text(merged)
    append = APPEND
    if decap:
        append = append.replace('airoha_eth.vxlan_encap=1',
                                'airoha_eth.vxlan_encap=1 airoha_eth.vxlan_decap_probe=1')
    dts.write_text(original + append)

if __name__ == '__main__':
    apply(sys.argv[1] if len(sys.argv) > 1 else '.',
          decap=os.environ.get('VXLAN_DECAP_PROBE') == '1')
