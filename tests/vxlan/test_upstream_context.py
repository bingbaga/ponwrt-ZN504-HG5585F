import importlib.util
from pathlib import Path
import unittest
import sys

sys.dont_write_bytecode = True

p = Path('ccs/vxlan-upstream-context.py')
spec = importlib.util.spec_from_file_location('context', p)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class UpstreamContext(unittest.TestCase):
    def test_round_trip_preserves_upstream_bridge_argument(self):
        source = '''static u8 airoha_ppe_get_lan_smac_id(struct airoha_eth *eth, const u8 *mac);
err = airoha_ppe_foe_entry_prepare(eth, &hwe, odev, offload_type,
                                   &data, l4proto, dsfield,
                                   &egress_dev,
                                   rule->is_bridge);
'''
        normalized = module.normalize(source)
        self.assertNotIn('rule->is_bridge', normalized)
        self.assertEqual(module.normalize(normalized, restore=True), source)

    def test_old_baseline_is_unchanged(self):
        source = 'old kernel without SMAC helper'
        self.assertEqual(module.normalize(source), source)
        self.assertEqual(module.normalize(source, restore=True), source)

    def test_unexpected_context_is_rejected(self):
        with self.assertRaises(ValueError):
            module.normalize('static u8 airoha_ppe_get_lan_smac_id( unexpected API')


if __name__ == '__main__':
    unittest.main()
