#!/usr/bin/env python3
"""Generate opt-in lab image inputs in the CCS build workspace only."""
from pathlib import Path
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

def apply(root):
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
    config.write_text(merged)
    dts.write_text(original + APPEND)

if __name__ == '__main__':
    apply(sys.argv[1] if len(sys.argv) > 1 else '.')
