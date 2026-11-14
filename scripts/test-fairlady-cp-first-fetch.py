import importlib.util
from pathlib import Path
import struct
import unittest


SCRIPT = Path(__file__).with_name('audit-fairlady-cp-first-fetch.py')
SPEC = importlib.util.spec_from_file_location('cp_first_fetch', SCRIPT)
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


class FirstFetchTest(unittest.TestCase):
    def test_pinned_firmware(self):
        image = (AUDIT.DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin').read_bytes()
        report = AUDIT.audit(image)
        self.assertTrue(report['firmware_sqe_enable_precedes_first_raw_pm4_copy'])
        self.assertFalse(report['production_fix_found'])
        self.assertFalse(report['new_boot_built'])
        self.assertFalse(report['crash_root_cause_proven'])
        damaged = bytearray(image)
        damaged[-1] ^= 1
        with self.assertRaises(ValueError):
            AUDIT.audit(damaged)

    def test_windows_and_literals(self):
        image = (AUDIT.DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin').read_bytes()
        code = AUDIT.code_segment(image)
        AUDIT.validate_windows(code)
        for address in (*AUDIT.WINDOWS, 0x8de0, 0x94d8, 0x94dc):
            damaged = bytearray(code)
            damaged[address - 0x4000] ^= 1
            with self.subTest(address=hex(address)), self.assertRaises(ValueError):
                AUDIT.validate_windows(damaged)

    def test_malformed_records(self):
        record = struct.pack('<4I', 0x4000, 0x1ba88, 0, 0) + bytes(0x1ba88)
        self.assertEqual(len(AUDIT.code_segment(record)), 0x1ba88)
        for damaged in (b'', b'\0', record[:-1], record + record,
                        struct.pack('<4I', 0x4000, 4, 0, 0) + b'\0' * 4):
            with self.subTest(size=len(damaged)), self.assertRaises(ValueError):
                AUDIT.code_segment(damaged)


if __name__ == '__main__':
    unittest.main()
