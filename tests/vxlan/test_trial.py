import pathlib
import subprocess
import unittest


class TrialDelayValidation(unittest.TestCase):
    def test_delay_is_bounded_before_any_device_access(self):
        script = pathlib.Path('scripts/vxlan-reinject-trial.sh').read_text()
        prefix = script.split('[ "$(cat /tmp/sysinfo/board_name)"', 1)[0]
        for delay in ['1', '2', '11', '-1', 'bad']:
            with self.subTest(delay=delay):
                result = subprocess.run(['sh', '-c', prefix, 'trial',
                                         '/root/vxlan-reinject-trials/test', delay, '2', '1'],
                                        capture_output=True)
                self.assertNotEqual(result.returncode, 0)
        for delay in ['3', '10']:
            result = subprocess.run(['sh', '-c', prefix, 'trial',
                                     '/root/vxlan-reinject-trials/test', delay, '2', '1'],
                                    capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == '__main__':
    unittest.main()
