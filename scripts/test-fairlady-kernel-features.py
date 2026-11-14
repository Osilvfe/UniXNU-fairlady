#!/usr/bin/env python3
"""Check the source-kernel feature gate without external build tools."""

import runpy
import struct
import unittest
from pathlib import Path


CHECK = runpy.run_path(str(Path(__file__).with_name('check-fairlady-kernel-features.py')))


def fixture(omit=(), version=1, protection=5, kind=0x0f):
    names = [name for name in CHECK['REQUIRED'] if name not in omit]
    data = bytearray(0x400)
    struct.pack_into('<8I', data, 0, 0xfeedfacf, 0x100000c, 0, 2, 2, 96, 0, 0)
    struct.pack_into('<II16s4Q4I', data, 32, 0x19, 72, b'__TEXT',
                     0x100000, 0x1000, 0, len(data), 7, protection, 0, 0)
    strings = bytearray(b'\0')
    for index, name in enumerate(names):
        struct.pack_into('<IBBHQ', data, 0x100 + index * 16, len(strings), kind, 1, 0,
                         0x100000 + 0x300 + CHECK['REQUIRED'].index(name) * 8)
        strings.extend(name.encode() + b'\0')
    struct.pack_into('<6I', data, 104, 2, 24, 0x100, len(names), 0x180, len(strings))
    data[0x180:0x180 + len(strings)] = strings
    struct.pack_into('<I', data, 0x300, version)
    return data


class KernelFeaturesTest(unittest.TestCase):
    def test_accepts_all_required_defined_features(self):
        result = CHECK['check_features'](fixture())
        self.assertEqual(result['native_signature_hash_cache_version'], 1)
        self.assertEqual(set(result['symbols']), set(CHECK['REQUIRED']))
        self.assertFalse(result['runtime_validation_observed'])

    def test_rejects_each_missing_feature(self):
        for name in CHECK['REQUIRED']:
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, 'missing native'):
                CHECK['check_features'](fixture(omit=(name,)))

    def test_rejects_undefined_symbols(self):
        with self.assertRaisesRegex(ValueError, 'missing native'):
            CHECK['check_features'](fixture(kind=1))

    def test_rejects_unknown_version(self):
        with self.assertRaisesRegex(ValueError, 'unsupported.*version'):
            CHECK['check_features'](fixture(version=2))

    def test_rejects_nonexecutable_preparation(self):
        with self.assertRaisesRegex(ValueError, 'not in executable'):
            CHECK['check_features'](fixture(protection=1))

    def test_rejects_symbol_outside_file_backed_memory(self):
        data = fixture()
        struct.pack_into('<Q', data, 0x108, 0x100800)
        with self.assertRaisesRegex(ValueError, 'no unique file-backed'):
            CHECK['check_features'](data)

    def test_accepts_counters_in_zero_fill_memory(self):
        data = fixture()
        for index in range(2, 5):
            struct.pack_into('<Q', data, 0x108 + index * 16, 0x100800 + index * 8)
        self.assertEqual(CHECK['check_features'](data)['native_signature_hash_cache_version'], 1)

    def test_rejects_counter_outside_virtual_memory(self):
        data = fixture()
        struct.pack_into('<Q', data, 0x128, 0x102000)
        with self.assertRaisesRegex(ValueError, 'no unique virtual'):
            CHECK['check_features'](data)

    def test_rejects_duplicate_feature(self):
        data = fixture()
        struct.pack_into('<I', data, 0x110, struct.unpack_from('<I', data, 0x100)[0])
        with self.assertRaisesRegex(ValueError, 'duplicate feature'):
            CHECK['check_features'](data)

    def test_rejects_wrong_architecture(self):
        data = fixture()
        struct.pack_into('<I', data, 4, 0x1000007)
        with self.assertRaisesRegex(ValueError, 'ARM64'):
            CHECK['check_features'](data)

    def test_rejects_relocatable_objects(self):
        data = fixture()
        struct.pack_into('<I', data, 12, 1)
        with self.assertRaisesRegex(ValueError, 'executable kernel'):
            CHECK['check_features'](data)

    def test_rejects_truncated_commands_and_tables(self):
        data = fixture()
        for limit in (12, 90, 0x120, 0x200):
            with self.subTest(limit=limit), self.assertRaises(ValueError):
                CHECK['check_features'](data[:limit])


if __name__ == '__main__':
    unittest.main()
