import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


SCRIPT = Path(__file__).with_name('audit-fairlady-gmu-raw-bootstrap.py')
SPEC = importlib.util.spec_from_file_location('raw_bootstrap', SCRIPT)
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


class BootstrapTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = (AUDIT.DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin').read_bytes()

    def test_fixtures_and_scope(self):
        report = AUDIT.audit(self.image)
        self.assertEqual(len(report['fixtures']), 9)
        self.assertTrue(report['mmio_is_emulated'])
        for name in ('firmware_modified', 'phone_operated', 'new_boot_built', 'production_fix_found',
                     'crash_root_cause_proven', 'gpu_execution_qualified'):
            self.assertFalse(report[name], name)
        for fixture in report['fixtures']:
            self.assertTrue(fixture['high_address_words_preserved'])
            self.assertLess(fixture['instructions'], 1000)
            self.assertEqual(fixture['writes'][-1], ['0x2054', '0x1'])

    def test_high_words_and_scratch_carry(self):
        fixture = AUDIT.emulate_bootstrap(self.image, 0x1ff80fffffff0, 0x1ff8100000000)
        writes = dict(fixture['writes'])
        self.assertEqual(writes['0x2014'], '0x1ff80')
        self.assertEqual(writes['0x2020'], '0x8')
        self.assertEqual(writes['0x2024'], '0x1ff81')
        self.assertEqual(writes['0x2004'], '0x1ff81')

    def test_mutation_refused(self):
        damaged = bytearray(self.image)
        damaged[-1] ^= 1
        with self.assertRaises(ValueError):
            AUDIT.audit(damaged)

    def test_invalid_addresses_and_indices(self):
        for scratch, ring, index in ((0, 0x1000, 0), (0x1000, 0, 0), (0x1001, 0x2000, 0),
                                     (0x1000, 0x2001, 0), (1 << 49, 0x1000, 0),
                                     (0x1000, 1 << 49, 0), (0x1000, 0x2000, -1),
                                     (0x1000, 0x2000, 6)):
            with self.subTest(scratch=scratch, ring=ring, index=index), self.assertRaises(ValueError):
                AUDIT.emulate_bootstrap(self.image, scratch, ring, index)

    def test_trace_contract_independent_of_executed_bytes(self):
        with patch.object(AUDIT, 'expected_trace', return_value=[]), self.assertRaises(ValueError):
            AUDIT.emulate_bootstrap(self.image, 0x1000, 0x2000)

    def test_existing_report_not_overwritten(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / 'report.json'
            output.write_text('preserve\n')
            with patch('sys.argv', [str(SCRIPT), '--output', str(output)]), self.assertRaises(FileExistsError):
                AUDIT.main()
            self.assertEqual(output.read_text(), 'preserve\n')


if __name__ == '__main__':
    unittest.main()
