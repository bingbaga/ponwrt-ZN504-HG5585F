#!/usr/bin/env python3
"""Normalize one known upstream call on staging copies for exact private patching."""
from pathlib import Path
import re
import sys

CALL = re.compile(
    r'(err = airoha_ppe_foe_entry_prepare\(eth, &hwe, odev, offload_type,\n'
    r'[ \t]*&data, l4proto, dsfield,\n(?P<indent>[ \t]*)&egress_dev)'
    r'(?P<bridge>,\n[ \t]*rule->is_bridge)?(?P<end>\);)')


def normalize(source, restore=False):
    if 'static u8 airoha_ppe_get_lan_smac_id(' not in source:
        return source
    matches = list(CALL.finditer(source))
    if len(matches) != 1:
        raise ValueError('expected exactly one known upstream PPE prepare call')
    match = matches[0]
    if bool(match['bridge']) == restore:
        raise ValueError('unexpected upstream bridge-argument state')
    suffix = ',\n' + match['indent'] + 'rule->is_bridge' if restore else ''
    replacement = match[1] + suffix + match['end']
    return source[:match.start()] + replacement + source[match.end():]


if __name__ == '__main__':
    path = Path(sys.argv[1])
    path.write_text(normalize(path.read_text(), restore=sys.argv[2] == 'restore'))
