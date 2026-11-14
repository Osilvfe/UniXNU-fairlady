#!/usr/bin/env python3
"""Reproduce the Run 36 signature-granule refusal in the actual ARM64 parser."""

import argparse
import hashlib
import json
import runpy
import struct
import unittest
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X1


CHECK = runpy.run_path(str(Path(__file__).with_name('check-fairlady-kernel-features.py')))
ARGUMENTS = None


def cache_directory(cache):
    if len(cache) < 56 or cache[:16] != b'dyld_v1   arm64\0':
        raise ValueError('expected the ARM64 dyld cache main file')
    offset, size = struct.unpack_from('<QQ', cache, 40)
    if size < 12 or offset > len(cache) or size > len(cache) - offset:
        raise ValueError('invalid cache signature bounds')
    signature = cache[offset:offset + size]
    magic, length, count = struct.unpack_from('>III', signature)
    if magic != 0xfade0cc0 or length > size or length < 12 or count > (length - 12) // 8:
        raise ValueError('invalid signature SuperBlob')
    directories = []
    for index in range(count):
        kind, position = struct.unpack_from('>II', signature, 12 + index * 8)
        if position < 12 + count * 8 or position > length - 8:
            raise ValueError('invalid SuperBlob index')
        blob_magic, blob_length = struct.unpack_from('>II', signature, position)
        if blob_length < 8 or blob_length > length - position:
            raise ValueError('invalid signature blob bounds')
        if kind == 0:
            if blob_magic != 0xfade0c02 or blob_length < 64:
                raise ValueError('invalid primary CodeDirectory')
            directories.append(signature[position:position + blob_length])
    if len(directories) != 1:
        raise ValueError('expected one primary CodeDirectory')
    return directories[0], offset


class CacheSignatureTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.kernel = ARGUMENTS.kernel.read_bytes()
        cls.segments, cls.symbols = CHECK['read_macho'](cls.kernel)
        cls.cache = ARGUMENTS.cache.read_bytes()
        cls.directory, cls.signature_offset = cache_directory(cls.cache)
        cls.version, cls.flags, cls.hash_offset, cls.identifier, cls.special_slots, cls.slots, cls.limit = (
            struct.unpack_from('>7I', cls.directory, 8))
        if cls.version >= 0x20300:
            cls.limit = struct.unpack_from('>Q', cls.directory, 56)[0] or cls.limit
        cls.hash_size, cls.hash_type, cls.platform, cls.shift = struct.unpack_from('4B', cls.directory, 36)
        cls.results = []
        address = cls.symbols['_cs_validate_codedirectory']
        cls.validator = cls.backed_bytes(address, 0x22c)
        if hashlib.sha256(cls.validator).hexdigest() != '3acf16d279177f3a59535f42341336d779c19df1a2d733dd6955e6ec1a2895be':
            raise ValueError('this reproduction requires the verified legacy Run 36 parser')

    @classmethod
    def backed_bytes(cls, address, size):
        for base, virtual_size, offset, file_size, protection in cls.segments:
            if base <= address and address + size <= base + file_size:
                return cls.kernel[offset + address - base:offset + address - base + size]
        raise ValueError('address is not file-backed')

    def execute(self, kernel_shift, directory=None):
        directory = self.directory if directory is None else directory
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        for base, virtual_size, offset, size, protection in self.segments:
            if not virtual_size:
                continue
            machine.mem_map(base & ~4095, ((base & 4095) + virtual_size + 4095) & ~4095)
            if size:
                machine.mem_write(base, self.kernel[offset:offset + size])
        machine.mem_write(self.symbols['_PAGE_SHIFT_CONST'], struct.pack('<I', kernel_shift))
        machine.mem_map(0x100000, 0x10000)
        machine.mem_write(0x100000, bytes(directory))
        machine.mem_map(0x200000, 0x10000)
        machine.mem_map(0x300000, 0x1000)
        visited = []

        def dispatch(current, address, size, user):
            if address == 0xfffffff007749b50:
                visited.append('unsupported_signature_page_shift')
            if address == self.symbols['_printf']:
                current.reg_write(UC_ARM64_REG_X0, 0)
                current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)
        machine.reg_write(UC_ARM64_REG_X0, 0x100000)
        machine.reg_write(UC_ARM64_REG_X1, len(directory))
        machine.reg_write(UC_ARM64_REG_SP, 0x210000)
        machine.reg_write(UC_ARM64_REG_LR, 0x300000)
        machine.emu_start(self.symbols['_cs_validate_codedirectory'], 0x300000, count=10000)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), 0x300000)
        result = machine.reg_read(UC_ARM64_REG_X0)
        self.results.append({'kernel_page_shift': kernel_shift, 'directory_page_shift': directory[39],
                             'return': result, 'rejected_at_page_shift_gate': bool(visited)})
        return result, visited

    def test_original_complete_16k_signing_blocks(self):
        self.assertEqual((self.hash_size, self.hash_type, self.shift), (32, 2, 14))
        self.assertEqual(self.limit, self.signature_offset)
        self.assertEqual(self.slots, (self.limit + 16383) // 16384)
        self.assertLessEqual(self.hash_offset + self.slots * 32, len(self.directory))
        for index in range(self.slots):
            block = self.cache[index * 16384:min((index + 1) * 16384, self.limit)]
            expected = self.directory[self.hash_offset + index * 32:self.hash_offset + (index + 1) * 32]
            self.assertEqual(hashlib.sha256(block).digest(), expected)

    def test_actual_4k_parser_refuses_original_directory_at_the_size_gate(self):
        self.assertEqual(self.execute(12), (85, ['unsupported_signature_page_shift']))

    def test_actual_boot_initialization_sets_a_4k_kernel_page_shift(self):
        address = 0xfffffff0079faedc
        code = self.backed_bytes(address, 16)
        self.assertEqual(code, bytes.fromhex('08bcfff01f2003d589018052092101b9'))
        self.assertEqual(self.symbols['_PAGE_SHIFT_CONST'], 0xfffffff00717d120)
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        machine.mem_map(address & ~4095, 4096)
        machine.mem_write(address, code)
        machine.mem_map(self.symbols['_PAGE_SHIFT_CONST'] & ~4095, 4096)
        machine.emu_start(address, address + 16, count=4)
        self.assertEqual(struct.unpack('<I', machine.mem_read(self.symbols['_PAGE_SHIFT_CONST'], 4))[0], 12)

    def test_emulated_16k_parser_control_accepts_the_original_structure(self):
        self.assertEqual(self.execute(14), (0, []))

    def test_changed_shift_control_only_passes_structural_validation(self):
        changed = bytearray(self.directory)
        changed[39] = 12
        self.assertEqual(self.execute(12, changed), (0, []))
        expected = changed[self.hash_offset:self.hash_offset + 32]
        self.assertNotEqual(hashlib.sha256(self.cache[:4096]).digest(), expected)

    def test_unsupported_8k_signature_stays_rejected(self):
        changed = bytearray(self.directory)
        changed[39] = 13
        for kernel_shift in (12, 14):
            with self.subTest(kernel_shift=kernel_shift):
                self.assertEqual(self.execute(kernel_shift, changed), (85, ['unsupported_signature_page_shift']))

    def test_malformed_directory_stays_rejected(self):
        changed = bytearray(self.directory)
        changed[:4] = bytes(4)
        self.assertEqual(self.execute(14, changed), (85, []))

    def test_corruption_in_every_native_quarter_breaks_the_original_hash(self):
        expected = self.directory[self.hash_offset:self.hash_offset + 32]
        for quarter in range(4):
            with self.subTest(quarter=quarter):
                changed = bytearray(self.cache[:16384])
                changed[quarter * 4096] ^= 1
                self.assertNotEqual(hashlib.sha256(changed).digest(), expected)

    def test_legacy_kernel_has_no_native_hash_cache_implementation(self):
        with self.assertRaisesRegex(ValueError, 'missing native signature hash-cache'):
            CHECK['check_features'](self.kernel)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', type=Path, required=True)
    parser.add_argument('--cache', type=Path, required=True)
    parser.add_argument('--report', type=Path)
    ARGUMENTS, remaining = parser.parse_known_args()
    result = unittest.main(argv=[__file__, *remaining], exit=False).result
    if result.wasSuccessful() and ARGUMENTS.report:
        ARGUMENTS.report.write_text(json.dumps({
            'kernel_sha256': hashlib.sha256(CacheSignatureTest.kernel).hexdigest(),
            'cache_sha256': hashlib.sha256(CacheSignatureTest.cache).hexdigest(),
            'directory_sha256': hashlib.sha256(CacheSignatureTest.directory).hexdigest(),
            'signature_offset': CacheSignatureTest.signature_offset,
            'code_limit': CacheSignatureTest.limit,
            'original_signing_blocks_verified': CacheSignatureTest.slots,
            'signature_page_shift': CacheSignatureTest.shift,
            'actual_boot_initializer_sets_kernel_page_shift': 12,
            'actual_legacy_parser_cases': CacheSignatureTest.results,
            'printf_is_the_only_stubbed_kernel_function': True,
            'kernel_or_cache_file_modified': False,
            'hardware_validation_observed': False,
        }, indent=2) + '\n')
    raise SystemExit(not result.wasSuccessful())
