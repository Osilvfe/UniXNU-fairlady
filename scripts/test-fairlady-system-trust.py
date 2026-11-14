#!/usr/bin/env python3
"""Reject reordered, modified, malformed and foreign trust modules."""
import hashlib
from pathlib import Path
import runpy
import struct
import subprocess
import unittest
from unittest.mock import patch


SUPPORT = runpy.run_path(str(Path(__file__).with_name('build-fairlady-system-trust.py')))
PACKER = runpy.run_path(str(Path(__file__).with_name('build-run40-source-prelink.py')))


def module(first=1):
    entries = b''.join(bytes([value]) * 20 + bytes([2, 0, 2, 0]) for value in (first, first + 1))
    return struct.pack('<I16sI', 2, bytes([first]) * 16, 2) + entries


class SystemTrustTest(unittest.TestCase):
    def test_remove_only_obsolete_spam_argument(self):
        config = (b'[[entry]]\ntype = "xnu"\npath = "Payloads/kernel.macho"\n'
                  b'args = "-v -enable_kprintf_spam native-ufs-root=1"\n')
        result, change = PACKER['append_kernel_args'](config, ['sheng-pmgr=2'], ['-enable_kprintf_spam'])
        self.assertEqual(change['after'], ['-v', 'native-ufs-root=1', 'sheng-pmgr=2'])
        self.assertEqual(change['removed'], ['-enable_kprintf_spam'])
        self.assertNotIn(b'-enable_kprintf_spam', result)
        for removals in (['absent'], ['-v', '-v']):
            with self.assertRaises(ValueError):
                PACKER['append_kernel_args'](config, [], removals)

    def test_normal_root_boot_and_explicit_probe_diagnostics(self):
        def config(arguments):
            return ('[[entry]]\ntype = "xnu"\npath = "Payloads/kernel.macho"\nargs = "' + arguments + '"\n').encode()

        for arguments in ('-v native-ufs-root=1 native-ufs-diagnostics=1',
                          'native-ufs-root=1 native-ufs-probe=0', 'native-ufs-probe=0x0'):
            PACKER['check_boot_probes'](config(arguments))
        for value in ('12', '13', '14', '0xc', '1'):
            with self.assertRaisesRegex(ValueError, 'intentionally panic'):
                PACKER['check_boot_probes'](config('native-ufs-root=1 native-ufs-probe=' + value))
            PACKER['check_boot_probes'](config('native-ufs-probe=' + value), True)
        for arguments in ('native-ufs-probe', 'native-ufs-probe=', 'native-ufs-probe=invalid'):
            with self.assertRaises(ValueError):
                PACKER['check_boot_probes'](config(arguments))

    def test_packer_requires_explicit_trust_choice(self):
        command = ['python', str(Path(__file__).with_name('build-run40-source-prelink.py'))]
        for option in ('kernel', 'prelink-report', 'output', 'output-fat', 'report'):
            command.extend(['--' + option, 'unused'])
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('one of the arguments --trust-cache --preserve-baseline-trust-cache is required', result.stderr)
        result = subprocess.run(command + ['--trust-cache', 'unused', '--preserve-baseline-trust-cache'],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('not allowed with argument', result.stderr)

    def test_der_and_original_payload(self):
        fields = b'\x16\x04IM4P\x16\x04trst\x16\x011\x04\x03abc'
        wrapped = bytes([0x30, len(fields)]) + fields
        self.assertEqual(SUPPORT['im4p_payload'](wrapped), b'abc')
        for value in (wrapped[:-1], wrapped + b'\0', wrapped.replace(b'IM4P', b'FAKE')):
            with self.assertRaises(ValueError):
                SUPPORT['im4p_payload'](value)
        for value in (b'', b'\x30\x80', b'\x30\x85abcde', b'\x30\x02a'):
            with self.assertRaises(ValueError):
                SUPPORT['der'](value)

    def test_entries_preserve_all_metadata(self):
        entries = SUPPORT['module_entries'](module())
        self.assertEqual(entries[0][20:], b'\x02\x00\x02\x00')
        malformed = [module()[:-1], module() + b'\0', bytes(72)]
        duplicate = bytearray(module())
        duplicate[48:68] = duplicate[24:44]
        malformed.append(duplicate)
        wrong_type = bytearray(module())
        wrong_type[44] = 5
        malformed.append(wrong_type)
        for value in malformed:
            with self.assertRaises(ValueError):
                SUPPORT['module_entries'](value)

    def test_pinned_bundle_and_static_order(self):
        modules = (module(), module(3))
        bundle = struct.pack('<III', 2, 12, 12 + len(modules[0])) + b''.join(modules)
        with self.assertRaisesRegex(ValueError, 'unchanged 20H392'):
            SUPPORT['check_bundle'](bundle)
        pins = tuple(hashlib.sha256(value).hexdigest() for value in modules)
        with patch.dict(SUPPORT['check_bundle'].__globals__, MODULE_SHA256=pins):
            self.assertEqual(SUPPORT['check_bundle'](bundle), modules)
            wrong_metadata = bytearray(bundle)
            wrong_metadata[58] = 0
            reversed_modules = bundle[:12] + modules[1] + modules[0]
            for value in (wrong_metadata, reversed_modules, bundle[:-1], bundle + b'\0'):
                with self.assertRaises(ValueError):
                    SUPPORT['check_bundle'](value)
            with self.assertRaises(ValueError):
                SUPPORT['check_bundle'](struct.pack('<IIII', 3, 16, 88, 160) + b''.join(modules))

    def test_actual_code_directory_hash_selection(self):
        directory = bytearray(44)
        struct.pack_into('>II', directory, 0, 0xfade0c02, 44)
        directory[36:40] = bytes([32, 2, 0, 14])
        signature = struct.pack('>IIIII', 0xfade0cc0, 64, 1, 0, 20) + directory
        cache = bytearray(128)
        cache[:16] = b'dyld_v1   arm64\0'
        struct.pack_into('<QQ', cache, 40, 128, len(signature))
        result, = SUPPORT['code_directories'](cache + signature)
        self.assertEqual(result['cdhash'], hashlib.sha256(directory).digest()[:20].hex())
        self.assertEqual(result['page_shift'], 14)
        with self.assertRaises(ValueError):
            SUPPORT['code_directories'](cache + signature[:-1])
        with self.assertRaises(ValueError):
            SUPPORT['code_directories'](b'')


if __name__ == '__main__':
    unittest.main()
