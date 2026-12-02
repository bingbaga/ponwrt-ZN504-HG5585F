#!/usr/bin/env python3
import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import unittest
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
SCRATCH = Path('/data/tmp/ponwrt-vxlan/collector-tests')
SCRATCH.mkdir(parents=True, exist_ok=True)
os.environ['TMPDIR'] = str(SCRATCH)

class DeviceManifest(unittest.TestCase):
    def test_inventory_comes_from_device_rootfs_not_cached_manifest(self):
        script = ROOT / 'ccs/collect-ct.py'
        self.assertTrue(script.is_file(), 'device-rootfs collector is missing')
        spec = importlib.util.spec_from_file_location('collector', script)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as scratch:
            p = Path(scratch) / 'installed'
            p.write_text('P:kernel\nV:6.18.60~new-r1\nA:aarch64\n\nP:kmod-vxlan\nV:6.18.60-r1\n\nP:vxlan\nV:7\n\n')
            packages = module.read_installed(p)
            self.assertEqual(packages, {'kernel':'6.18.60~new-r1', 'kmod-vxlan':'6.18.60-r1', 'vxlan':'7'})
            p.write_text('P:vxlan\nV:7\n\nP:vxlan\nV:8\n')
            with self.assertRaises(ValueError):
                module.read_installed(p)

if __name__ == '__main__':
    unittest.main()
