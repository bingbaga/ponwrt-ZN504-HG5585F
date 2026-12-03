#!/usr/bin/env python3
"""Exercise generated lab inputs without altering a production configuration."""
import importlib.util
import os
import sys
sys.dont_write_bytecode = True
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCRATCH = Path('/data/tmp/ponwrt-vxlan/profile-tests')
SCRATCH.mkdir(parents=True, exist_ok=True)
os.environ['TMPDIR'] = str(SCRATCH)

class LabProfile(unittest.TestCase):
    def test_explicit_lab_profile_adds_packages_and_preserves_boot_arguments(self):
        script = ROOT / 'ccs/vxlan-lab-profile.py'
        self.assertTrue(script.is_file(), 'lab profile generator is missing')
        spec = importlib.util.spec_from_file_location('profile', script)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as scratch:
            tree = Path(scratch)
            (tree / 'scripts').mkdir()
            (tree / 'scripts/kconfig.pl').symlink_to(ROOT / 'scripts/kconfig.pl')
            (tree / 'configs').mkdir()
            (tree / 'configs/vxlan-experimental.config').symlink_to(ROOT / 'configs/vxlan-experimental.config')
            (tree / '.config').write_text('CONFIG_TARGET_PER_DEVICE_ROOTFS=y\nCONFIG_PACKAGE_uhttpd=y\n# CONFIG_PACKAGE_kmod-vxlan is not set\n')
            dts = tree / 'target/linux/airoha/dts/an7581-fiberhome-hg5585f-ct.dts'
            dts.parent.mkdir(parents=True)
            dts.write_text('/dts-v1/;\n/ { model = "FiberHome HG5585F CT"; };\n')
            mt76 = tree / 'package/kernel/mt76/Makefile'
            mt76.parent.mkdir(parents=True)
            mt76.write_text('  MODPARAMS.mt7915e:=wed_enable=Y npu_enable=1\n')
            module.apply(tree)
            config = (tree / '.config').read_text()
            self.assertIn('CONFIG_PACKAGE_kmod-vxlan=y', config)
            self.assertIn('CONFIG_PACKAGE_vxlan=y', config)
            self.assertIn('CONFIG_TARGET_PER_DEVICE_ROOTFS=y', config)
            self.assertIn('CONFIG_PACKAGE_uhttpd=y', config)
            self.assertNotIn('CONFIG_CMDLINE_FORCE', config)
            self.assertIn('ubi.fm_autoconvert=1 airoha_eth.vxlan_encap=1', dts.read_text())
            self.assertNotIn('vxlan_decap_probe=1', dts.read_text())
            first = dts.read_text()
            module.apply(tree)
            self.assertEqual(first, dts.read_text(), 'reapplying must not duplicate boot parameters')
            module.apply(tree, decap=True)
            self.assertIn('airoha_eth.vxlan_decap_probe=1', dts.read_text())
            self.assertIn('npu_enable=0', mt76.read_text())
            module.apply(tree)
            self.assertNotIn('vxlan_decap_probe=1', dts.read_text())
            self.assertIn('npu_enable=1', mt76.read_text())

if __name__ == '__main__':
    unittest.main()
