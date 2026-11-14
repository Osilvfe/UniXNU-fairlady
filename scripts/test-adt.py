#!/usr/bin/env python3
"""Check the emitted ADT and its GIC/CPU facts for OnePlus 15T (fairlady, SM8850)."""
import importlib.util
import struct
import subprocess
import tempfile
import unittest
import zlib
from pathlib import Path

spec = importlib.util.spec_from_file_location('adt', Path(__file__).with_name('make-fairlady-adt.py'))
adt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(adt)


def decode(data):
    nodes = {}
    def parse(at, parent):
        prop_count, child_count = struct.unpack_from('<II', data, at)
        at += 8
        props = {}
        for _ in range(prop_count):
            name, size = struct.unpack_from('<32sI', data, at)
            at += 36
            key = name.rstrip(b'\0').decode()
            assert key not in props and at + size <= len(data)
            props[key] = data[at:at + size]
            at += (size + 3) & ~3
        path = parent + '/' + props['name'].rstrip(b'\0').decode()
        nodes[path] = props
        for _ in range(child_count):
            at = parse(at, path)
        return at
    assert parse(0, '') == len(data)
    return nodes


class AdtTest(unittest.TestCase):
    def test_platform_uuid_identity_fields(self):
        nodes = decode(adt.make_tree(0x100000000, bytes(64), packed_ramdisk=True,
                                    ephemeral_data=True, chip_id=0x8850,
                                    unique_chip_id=0x1570000000000001))
        chosen = nodes['/device-tree/chosen']
        manifest = nodes['/device-tree/chosen/manifest-properties']
        self.assertEqual(chosen['chip-id'], struct.pack('<I', 0x8850))
        self.assertEqual(chosen['unique-chip-id'], struct.pack('<Q', 0x1570000000000001))
        self.assertEqual(manifest['CHIP'], chosen['chip-id'])
        self.assertEqual(manifest['ECID'], chosen['unique-chip-id'])
        other = decode(adt.make_tree(0x20000000, bytes(64), chip_id=0x1122,
                                    unique_chip_id=0x1020304050607080))
        self.assertEqual(other['/device-tree/chosen/manifest-properties']['ECID'],
                         struct.pack('<Q', 0x1020304050607080))

    def test_platform_identity_rejects_missing_zero_overflow_and_wrong_types(self):
        for chip_id, unique_chip_id in ((None, 1), (1, None), (0, 1), (1, 0),
                                       (-1, 1), (1, -1), (1 << 32, 1), (1, 1 << 64),
                                       (True, 1), (1, True), ('8850', 1), (1, 1.0)):
            with self.subTest(chip_id=chip_id, unique_chip_id=unique_chip_id):
                with self.assertRaises(ValueError):
                    adt.make_tree(0x20000000, bytes(64), chip_id=chip_id,
                                  unique_chip_id=unique_chip_id)

    def test_cli_forwards_hex_platform_identity(self):
        with tempfile.TemporaryDirectory(prefix='fairlady-adt-identity-') as temporary:
            output = Path(temporary) / 'kernel.adt'
            result = subprocess.run(['python', str(Path(adt.__file__)), '--output', str(output),
                                     '--chip-id', '8850', '--unique-chip-id', '1570000000000001'],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            chosen = adt.chosen_properties(output.read_bytes())
            self.assertEqual(chosen['chip-id'], struct.pack('<I', 0x8850))
            self.assertEqual(chosen['unique-chip-id'], struct.pack('<Q', 0x1570000000000001))

    def test_ephemeral_data_is_an_explicit_ram_input(self):
        uuid = 'DADD93F8-DBBF-4B17-A1DF-0F11E64172F7'
        original = adt.make_tree(0x10000000, bytes(range(64)), trust_cache=True,
                                 root_match_uuid=uuid, iphone_identity=True)
        updated, previous = adt.resize_owned_memory(original, 0x20000000, uuid, ram_data=True)
        self.assertEqual(previous, 0x10000000)
        before, after = decode(original), decode(updated)
        self.assertEqual(after['/device-tree/chosen'].pop('ephemeral-storage'), struct.pack('<I', 1))
        self.assertEqual(after['/device-tree/chosen/memory-map'].pop('RAMDisk'), bytes(16))
        after['/device-tree/chosen']['darwinboot-memory-size'] = struct.pack('<Q', 0x10000000)
        self.assertEqual(before, after)
        with self.assertRaises(ValueError):
            adt.make_tree(0x20000000, bytes(64), ephemeral_data=True)

    def test_source_regeneration_changes_only_requested_owned_window(self):
        uuid = 'DADD93F8-DBBF-4B17-A1DF-0F11E64172F7'
        original = adt.make_tree(0x10000000, bytes(range(64)), trust_cache=True,
                                 root_match_uuid=uuid, iphone_identity=True)
        updated, previous = adt.resize_owned_memory(original, 0x20000000, uuid)
        self.assertEqual(previous, 0x10000000)
        before, after = decode(original), decode(updated)
        self.assertEqual(struct.unpack('<Q', after['/device-tree/chosen']['darwinboot-memory-size']), (0x20000000,))
        after['/device-tree/chosen']['darwinboot-memory-size'] = before['/device-tree/chosen']['darwinboot-memory-size']
        self.assertEqual(before, after)
        for invalid in (0, 0x08000000, 0x20000001, 0x200200000):
            with self.assertRaises(ValueError):
                adt.resize_owned_memory(original, invalid, uuid)
        with self.assertRaises(ValueError):
            adt.resize_owned_memory(original[:-1], 0x20000000, uuid)
        with self.assertRaises(ValueError):
            adt.resize_owned_memory(original, 0x20000000, 'wrong-volume')
        mutated = original.replace(b'iPhone10,3', b'iPhone10,4', 1)
        with self.assertRaises(ValueError):
            adt.resize_owned_memory(mutated, 0x20000000, uuid)

    def test_complete_ios_identity_preserves_real_hardware(self):
        nodes = decode(adt.make_tree(0x20000000, bytes(64), iphone_identity=True))
        self.assertEqual(nodes['/device-tree']['model'], b'iPhone10,3\0')
        self.assertEqual(nodes['/device-tree']['target-type'], b'D22\0')
        self.assertEqual(nodes['/device-tree']['compatible'], b'oneplus,fairlady\0qcom,sm8850\0')
        product = nodes['/device-tree/product']
        self.assertEqual(product['product-name'], b'iPhone X\0')
        self.assertEqual(product['product-description'], b'iPhone X\0')
        self.assertEqual(product['model'], b'PLZ110\0')
        self.assertEqual(product['artwork-device-idiom'], b'phone\0')
        self.assertEqual(product['artwork-scale-factor'], struct.pack('<I', 3))
        self.assertEqual(product['thin-bezel'], struct.pack('<I', 1))
        self.assertEqual(nodes['/device-tree/chosen']['display-scale'], struct.pack('<I', 3))
        buttons = nodes['/device-tree/buttons']
        self.assertEqual(buttons['home-button-type'], struct.pack('<I', 2))
        self.assertEqual(buttons['button-names'], b'hold\0voldown\0volup\0')
        self.assertNotIn(b'menu', buttons['button-names'])

    def test_exact_historical_profile_can_upgrade_identity(self):
        uuid = 'DADD93F8-DBBF-4B17-A1DF-0F11E64172F7'
        original = adt.make_tree(0x10000000, bytes(range(64)), trust_cache=True,
                                 root_match_uuid=uuid, iphone_identity=True, legacy_iphone_identity=True)
        updated, previous = adt.resize_owned_memory(original, 0x20000000, uuid, ram_data=True)
        self.assertEqual(previous, 0x10000000)
        before, after = decode(original), decode(updated)
        self.assertEqual(before['/device-tree']['model'], b'OnePlus 15T\0')
        self.assertNotIn('target-type', before['/device-tree'])
        self.assertEqual(after['/device-tree']['model'], b'iPhone10,3\0')
        for path in before:
            if path.startswith(('/device-tree/arm-io', '/device-tree/cpus')):
                self.assertEqual(before[path], after[path])
        for key in ('certificate-production-status', 'effective-production-status-ap',
                    'certificate-security-mode', 'effective-security-mode-sep'):
            self.assertEqual(before['/device-tree/chosen'][key], after['/device-tree/chosen'][key])
        for value in (original.replace(b'OnePlus 15T', b'OtherXX 15T', 1),
                      original.replace(b'qcom,sm8850', b'qcom,sm8750', 1)):
            with self.assertRaises(ValueError):
                adt.resize_owned_memory(value, 0x20000000, uuid)

    def test_tree_contract(self):
        nodes = decode(adt.make_tree(0x10000000, bytes(range(64))))
        root = '/device-tree'
        self.assertTrue({root + '/' + n for n in ('chosen', 'cpus', 'arm-io', 'defaults', 'options')} <= nodes.keys())
        self.assertEqual(nodes[root + '/chosen']['random-seed'], bytes(range(64)))
        self.assertEqual(struct.unpack('<Q', nodes[root + '/chosen']['darwinboot-memory-size']), (0x10000000,))
        self.assertEqual(nodes[root + '/chosen']['dram-base'], bytes(8))
        self.assertEqual(nodes[root + '/chosen']['dram-size'], bytes(8))
        self.assertEqual(list(nodes[root + '/chosen/memory-map']), ['name'])
        self.assertEqual(nodes[root + '/cpus/cpu0']['reg'], bytes(4))
        self.assertFalse(any('/cpu1' in p or '/psci' in p or '/ufshc' in p for p in nodes))
        bank = nodes[root + '/chosen']['nvram-proxy-data']
        self.assertEqual(struct.unpack_from('<I', bank, 16)[0], zlib.adler32(bank[20:]))
        for at in (0, 32, 2096):
            header = bank[at:at + 16]
            checksum = sum(header[:1] + header[2:])
            while checksum > 255:
                checksum = (checksum & 255) + (checksum >> 8)
            self.assertEqual(header[1], checksum)

    def test_gic_mapping(self):
        nodes = decode(adt.make_tree(0x10000000, bytes(64)))
        bus = struct.unpack('<3Q', nodes['/device-tree/arm-io']['ranges'])
        reg = struct.unpack('<4Q', nodes['/device-tree/arm-io/intc']['reg'])
        self.assertEqual((bus[1] + reg[0] - bus[0], bus[1] + reg[2] - bus[0]), (adt.GIC_BASE, adt.GICR_BASE))
        self.assertLessEqual(reg[2] + reg[3], bus[2])
        self.assertEqual(adt.GIC_BASE, 0x17000000)
        self.assertEqual(adt.GICR_BASE, 0x17080000)
        self.assertEqual(nodes['/device-tree/arm-io/intc']['interrupt-controller'], b'master\0')
        self.assertEqual(nodes['/device-tree/arm-io/timer']['device_type'], b'timer\0')
        self.assertEqual(nodes['/device-tree/arm-io/timer']['timebase-frequency'], struct.pack('<I', adt.TIMEBASE))

    def test_ramdisk_mapping(self):
        nodes = decode(adt.make_tree(0x10000000, bytes(64), ramdisk=True, trust_cache=True))
        self.assertEqual(nodes['/device-tree/chosen/memory-map']['RAMDisk'], bytes(16))
        self.assertEqual(nodes['/device-tree/chosen/memory-map']['TrustCache'], bytes(16))


if __name__ == '__main__':
    unittest.main()
