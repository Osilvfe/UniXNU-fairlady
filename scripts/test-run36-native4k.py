#!/usr/bin/env python3
"""Instruction-level regression tests for the Run 36 native-4K side-table patch."""

import argparse
import hashlib
import json
import runpy
import struct
import tempfile
import unittest
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2
from unicorn.arm64_const import UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5
from unicorn.arm64_const import UC_ARM64_REG_X6, UC_ARM64_REG_X7


PATCH = runpy.run_path(str(Path(__file__).with_name('patch-run36-native4k.py')))
ARGUMENTS = None


def synthetic_directory(page_shift):
    directory = bytearray(0x90)
    struct.pack_into('>IIIIIII', directory, 0,
                     0xfade0c02, len(directory), 0x20400, 0, 0x70, 0, 0)
    struct.pack_into('>I', directory, 28, 1)
    struct.pack_into('>I', directory, 32, 4096)
    struct.pack_into('4B', directory, 36, 32, 2, 0, page_shift)
    struct.pack_into('>Q', directory, 56, 4096)
    directory[0x70:] = hashlib.sha256(bytes(4096)).digest()
    return bytes(directory)


def signed_directory(data):
    block_size = 16384
    hashes = b''.join(
        hashlib.sha256(data[offset:offset + block_size]).digest()
        for offset in range(0, len(data), block_size)
    )
    hash_offset = 0x80
    directory = bytearray(hash_offset + len(hashes))
    struct.pack_into('>IIIIIII', directory, 0, 0xfade0c02, len(directory),
                     0x20400, 0, hash_offset, 0, 0)
    struct.pack_into('>I', directory, 28, len(hashes) // 32)
    struct.pack_into('>I', directory, 32, len(data))
    struct.pack_into('4B', directory, 36, 32, 2, 0, 14)
    struct.pack_into('>Q', directory, 56, len(data))
    directory[hash_offset:] = hashes
    return bytes(directory)


class Native4KPatchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix='test-run36-native4k-')
        cls.output = Path(cls.temporary.name) / 'kernel.macho'
        cls.report_path = Path(cls.temporary.name) / 'report.json'
        cls.report = PATCH['patch_kernel'](ARGUMENTS.kernel, cls.output, cls.report_path)
        cls.before = ARGUMENTS.kernel.read_bytes()
        cls.kernel = cls.output.read_bytes()
        cls.segments, cls.symbols = PATCH['parse_macho'](cls.kernel)
        cls.injection = {
            name: int(value, 16)
            for name, value in cls.report['injection_symbols'].items()
        }

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    @classmethod
    def backed_bytes(cls, address, size):
        offset = PATCH['address_offset'](cls.segments, address, size)
        return cls.kernel[offset:offset + size]

    @classmethod
    def virtual_bytes(cls, address, size):
        for segment in cls.segments.values():
            start = segment['address']
            if start <= address and address + size <= start + segment['file_size']:
                offset = segment['offset'] + address - start
                return cls.kernel[offset:offset + size]
        raise ValueError(f'unbacked virtual range {address:#x}+{size:#x}')

    @classmethod
    def mapped_machine(cls):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        mapped = []
        for segment in cls.segments.values():
            if not segment['virtual_size']:
                continue
            start = segment['address'] & ~4095
            end = (segment['address'] + segment['virtual_size'] + 4095) & ~4095
            if any(start < other_end and end > other_start for other_start, other_end in mapped):
                continue
            machine.mem_map(start, end - start)
            mapped.append((start, end))
            if segment['file_size']:
                machine.mem_write(segment['address'], cls.kernel[
                    segment['offset']:segment['offset'] + segment['file_size']])
        return machine

    def test_patch_is_deterministic_and_bounded(self):
        self.assertEqual(hashlib.sha256(self.before).hexdigest(), PATCH['RUN36_SHA256'])
        self.assertEqual(hashlib.sha256(self.kernel).hexdigest(),
                         self.report['output_kernel_sha256'])
        self.assertEqual(len(self.before), len(self.kernel))
        allowed = [
            (PATCH['address_offset'](self.segments, PATCH['CODE_CAVE_ADDRESS']),
             PATCH['address_offset'](self.segments, PATCH['CODE_CAVE_ADDRESS']) +
             self.report['injection_bytes']),
            (PATCH['address_offset'](self.segments, PATCH['CODEDIRECTORY_GATE_ADDRESS']),
             PATCH['address_offset'](self.segments, PATCH['CODEDIRECTORY_GATE_ADDRESS']) + 4),
            (PATCH['address_offset'](self.segments, PATCH['UBC_ADD_ADDRESS']),
             PATCH['address_offset'](self.segments, PATCH['UBC_ADD_ADDRESS']) + 16),
            (PATCH['address_offset'](self.segments, PATCH['VALIDATE_HASH_ADDRESS']),
             PATCH['address_offset'](self.segments, PATCH['VALIDATE_HASH_ADDRESS']) + 16),
        ]
        changed = [index for index, pair in enumerate(zip(self.before, self.kernel))
                   if pair[0] != pair[1]]
        self.assertTrue(changed)
        self.assertTrue(all(any(start <= index < end for start, end in allowed)
                            for index in changed))
        self.assertEqual(self.report['instruction_relocation_complete'], True)
        self.assertEqual(self.report['abi_qualified'], True)
        self.assertEqual(self.report['loadable'], True)
        self.assertEqual(self.report['runtime_qualified'], False)

    def test_absolute_entry_detours_and_trampolines(self):
        expected_stub = struct.pack('<IIQ', 0x58000050, 0xd61f0200,
                                    self.injection['native_ubc_cs_blob_add'])
        self.assertEqual(self.backed_bytes(PATCH['UBC_ADD_ADDRESS'], 16), expected_stub)
        expected_stub = struct.pack('<IIQ', 0x58000050, 0xd61f0200,
                                    self.injection['native_validate_hash'])
        self.assertEqual(self.backed_bytes(PATCH['VALIDATE_HASH_ADDRESS'], 16), expected_stub)
        ubc_trampoline = self.backed_bytes(self.injection['n4k_original_ubc_add'], 32)
        hash_trampoline = self.backed_bytes(
            self.injection['n4k_original_validate_hash'], 32)
        self.assertEqual(ubc_trampoline[:16], PATCH['EXPECTED_UBC_PROLOGUE'])
        self.assertEqual(hash_trampoline[:16], PATCH['EXPECTED_HASH_PROLOGUE'])
        self.assertEqual(struct.unpack_from('<Q', ubc_trampoline, 24)[0],
                         PATCH['UBC_ADD_ADDRESS'] + 16)
        self.assertEqual(struct.unpack_from('<Q', hash_trampoline, 24)[0],
                         PATCH['VALIDATE_HASH_ADDRESS'] + 16)

    def execute_directory_validator(self, page_shift):
        machine = self.mapped_machine()
        directory_address = 0x100000
        stack_address = 0x200000
        stop_address = 0x300000
        machine.mem_map(directory_address, 0x1000)
        directory = synthetic_directory(page_shift)
        machine.mem_write(directory_address, directory)
        machine.mem_map(stack_address, 0x10000)
        machine.mem_map(stop_address, 0x1000)

        def dispatch(current, address, _size, _user):
            if address == self.symbols['_printf']:
                current.reg_write(UC_ARM64_REG_X0, 0)
                current.reg_write(UC_ARM64_REG_PC,
                                  current.reg_read(UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)
        machine.reg_write(UC_ARM64_REG_X0, directory_address)
        machine.reg_write(UC_ARM64_REG_X1, len(directory))
        machine.reg_write(UC_ARM64_REG_SP, stack_address + 0xf000)
        machine.reg_write(UC_ARM64_REG_LR, stop_address)
        machine.emu_start(self.symbols['_cs_validate_codedirectory'], stop_address,
                          count=10000)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop_address)
        return machine.reg_read(UC_ARM64_REG_X0)

    def test_codedirectory_gate_accepts_only_4k_and_16k(self):
        self.assertEqual(self.execute_directory_validator(12), 0)
        self.assertEqual(self.execute_directory_validator(14), 0)
        self.assertEqual(self.execute_directory_validator(13), 85)

    @staticmethod
    def return_from_hook(machine, value=0):
        machine.reg_write(UC_ARM64_REG_X0, value)
        machine.reg_write(UC_ARM64_REG_PC, machine.reg_read(UC_ARM64_REG_LR))

    def hash_callbacks(self, machine):
        descriptor = self.symbols['_cs_hash_sha256']
        init, update, final = struct.unpack('<QQQ', self.virtual_bytes(descriptor + 24, 24))
        contexts = {}

        def dispatch(current, address, _size, _user):
            if address == init:
                context = current.reg_read(UC_ARM64_REG_X0)
                contexts[context] = hashlib.sha256()
            elif address == update:
                context = current.reg_read(UC_ARM64_REG_X0)
                data = current.reg_read(UC_ARM64_REG_X1)
                size = current.reg_read(UC_ARM64_REG_X2)
                contexts[context].update(bytes(current.mem_read(data, size)))
            elif address == final:
                destination = current.reg_read(UC_ARM64_REG_X0)
                context = current.reg_read(UC_ARM64_REG_X1)
                current.mem_write(destination, contexts.pop(context).digest())
            else:
                return
            current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)

    def execute_native_hash(self, data, expected, code_limit=4096, state=2):
        machine = self.mapped_machine()
        blob_address = 0x100000
        data_address = 0x110000
        hashes_address = 0x120000
        result_address = 0x130000
        stack_address = 0x200000
        stop_address = 0x300000
        for address in (blob_address, data_address, hashes_address, result_address,
                        stop_address):
            machine.mem_map(address, 0x1000)
        machine.mem_map(stack_address, 0x10000)
        machine.mem_write(data_address, bytes(data))
        machine.mem_write(hashes_address, expected)
        cdhash = hashlib.sha256(b'synthetic CodeDirectory').digest()[:20]
        vnode = 0x12345678
        blob = bytearray(0x100)
        struct.pack_into('<Q', blob, 8, vnode)
        struct.pack_into('<q', blob, 40, 0)
        struct.pack_into('<q', blob, 48, 0)
        struct.pack_into('<q', blob, 56, 16384)
        struct.pack_into('<Q', blob, 80, 0xdead0000)
        blob[88:108] = cdhash
        struct.pack_into('<Q', blob, 112, self.symbols['_cs_hash_sha256'])
        struct.pack_into('<I', blob, 120, 14)
        struct.pack_into('<Q', blob, 128, 0xbeef0000)
        machine.mem_write(blob_address, bytes(blob))
        entry = struct.pack('<IIQqQQQQ20s12s', state, 32, vnode, 0, code_limit,
                            4096, hashes_address, 1, cdhash, bytes(12))
        self.assertEqual(len(entry), 88)
        machine.mem_write(PATCH['TABLE_ADDRESS'], entry)
        self.hash_callbacks(machine)
        machine.reg_write(UC_ARM64_REG_X0, blob_address)
        machine.reg_write(UC_ARM64_REG_X1, 0)
        machine.reg_write(UC_ARM64_REG_X2, 0)
        machine.reg_write(UC_ARM64_REG_X3, data_address)
        machine.reg_write(UC_ARM64_REG_X4, result_address)
        machine.reg_write(UC_ARM64_REG_X5, result_address + 8)
        machine.reg_write(UC_ARM64_REG_SP, stack_address + 0xf000)
        machine.reg_write(UC_ARM64_REG_LR, stop_address)
        machine.emu_start(self.injection['native_validate_hash'], stop_address,
                          count=100000)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop_address)
        processed = struct.unpack('<Q', machine.mem_read(result_address, 8))[0]
        tainted = struct.unpack('<I', machine.mem_read(result_address + 8, 4))[0]
        return machine.reg_read(UC_ARM64_REG_X0), processed, tainted

    def test_native_fault_uses_derived_4k_digest(self):
        data = bytes((index * 17 + 3) & 0xff for index in range(4096))
        expected = hashlib.sha256(data).digest()
        self.assertEqual(self.execute_native_hash(data, expected), (1, 4096, 0))
        changed = bytearray(data)
        changed[2048] ^= 1
        self.assertEqual(self.execute_native_hash(changed, expected), (1, 4096, 1))

    def test_missing_cache_fails_closed_without_16k_panic(self):
        data = bytes(4096)
        expected = hashlib.sha256(data).digest()
        self.assertEqual(self.execute_native_hash(data, expected, state=0),
                         (0, 4096, 1))

    def test_partial_native_page_preserves_nx(self):
        data = bytes((index * 5 + 1) & 0xff for index in range(4096))
        expected = hashlib.sha256(data[:3000]).digest()
        self.assertEqual(self.execute_native_hash(data, expected, code_limit=3000),
                         (1, 4096, 2))

    def execute_prepare(self, file_data, original_result=0, signed_data=None):
        machine = self.mapped_machine()
        signature_address = 0x100000
        directory_address = 0x110000
        signature_pointer = 0x120000
        returned_blob = 0x130000
        storage_address = 0x400000
        buffer_address = 0x500000
        stack_address = 0x700000
        stop_address = 0x800000
        for address in (signature_address, directory_address, signature_pointer,
                        returned_blob, storage_address, stop_address):
            machine.mem_map(address, 0x1000)
        machine.mem_map(buffer_address, 0x100000)
        machine.mem_map(stack_address, 0x10000)

        directory = signed_directory(file_data if signed_data is None else signed_data)
        signature = bytes((index * 11 + 7) & 0xff for index in range(0x180))
        machine.mem_write(signature_address, signature)
        machine.mem_write(directory_address, directory)
        machine.mem_write(signature_pointer, struct.pack('<Q', signature_address))
        machine.mem_write(self.symbols['_kernel_map'], struct.pack('<Q', 0xabcdef00))
        self.hash_callbacks(machine)

        vnode = 0x123456789abcdef0
        platform = 7
        cpu_type = 0x0100000c
        cpu_subtype = 2
        base_offset = 0x4000
        image_params = 0x2468ace0
        flags = 0x13579bdf
        context = 0x11112222
        credential = 0x33334444
        process = 0x55556666
        allocations = [(storage_address, 0x1000), (buffer_address, 0x100000)]
        calls = {
            'alloc': [], 'free': [], 'protect': [], 'read': [],
            'original': [], 'printf': 0,
        }

        def dispatch(current, address, _size, _user):
            if address == self.symbols['_cs_validate_csblob']:
                self.assertEqual(current.reg_read(UC_ARM64_REG_X0), signature_address)
                self.assertEqual(current.reg_read(UC_ARM64_REG_X1), len(signature))
                current.mem_write(current.reg_read(UC_ARM64_REG_X2),
                                  struct.pack('<Q', directory_address))
                current.mem_write(current.reg_read(UC_ARM64_REG_X3), bytes(8))
                current.mem_write(current.reg_read(UC_ARM64_REG_X4), bytes(8))
                self.return_from_hook(current)
            elif address == self.symbols['_kmem_alloc']:
                allocation = allocations[len(calls['alloc'])]
                calls['alloc'].append((current.reg_read(UC_ARM64_REG_X0),
                                       current.reg_read(UC_ARM64_REG_X2)))
                self.assertEqual(current.reg_read(UC_ARM64_REG_X2), allocation[1])
                current.mem_write(current.reg_read(UC_ARM64_REG_X1),
                                  struct.pack('<Q', allocation[0]))
                self.return_from_hook(current)
            elif address == self.symbols['_kmem_free']:
                calls['free'].append((current.reg_read(UC_ARM64_REG_X1),
                                      current.reg_read(UC_ARM64_REG_X2)))
                self.return_from_hook(current)
            elif address == self.symbols['_vfs_context_current']:
                self.return_from_hook(current, context)
            elif address == self.symbols['_vfs_context_ucred']:
                self.assertEqual(current.reg_read(UC_ARM64_REG_X0), context)
                self.return_from_hook(current, credential)
            elif address == self.symbols['_current_proc']:
                self.return_from_hook(current, process)
            elif address == self.symbols['_vn_rdwr']:
                stack = current.reg_read(UC_ARM64_REG_SP)
                residual, passed_process = struct.unpack(
                    '<QQ', current.mem_read(stack, 16))
                length = current.reg_read(UC_ARM64_REG_X3)
                position = current.reg_read(UC_ARM64_REG_X4)
                calls['read'].append({
                    'operation': current.reg_read(UC_ARM64_REG_X0),
                    'vnode': current.reg_read(UC_ARM64_REG_X1),
                    'length': length,
                    'position': position,
                    'segment': current.reg_read(UC_ARM64_REG_X5),
                    'flags': current.reg_read(UC_ARM64_REG_X6),
                    'credential': current.reg_read(UC_ARM64_REG_X7),
                    'process': passed_process,
                })
                self.assertEqual(position, base_offset)
                self.assertEqual(length, len(file_data))
                current.mem_write(current.reg_read(UC_ARM64_REG_X2), file_data)
                current.mem_write(residual, struct.pack('<I', 0))
                self.return_from_hook(current)
            elif address == self.symbols['_vm_map_protect']:
                calls['protect'].append(tuple(
                    current.reg_read(register) for register in (
                        UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                        UC_ARM64_REG_X3, UC_ARM64_REG_X4)))
                self.return_from_hook(current)
            elif address == self.injection['n4k_original_ubc_add']:
                stack = current.reg_read(UC_ARM64_REG_SP)
                stack_flags, stack_returned_blob = struct.unpack(
                    '<QQ', current.mem_read(stack, 16))
                calls['original'].append((
                    current.reg_read(UC_ARM64_REG_X0),
                    current.reg_read(UC_ARM64_REG_X1),
                    current.reg_read(UC_ARM64_REG_X2),
                    current.reg_read(UC_ARM64_REG_X3),
                    current.reg_read(UC_ARM64_REG_X4),
                    current.reg_read(UC_ARM64_REG_X5),
                    current.reg_read(UC_ARM64_REG_X6),
                    current.reg_read(UC_ARM64_REG_X7),
                    stack_flags, stack_returned_blob,
                ))
                current.mem_write(stack_returned_blob, struct.pack('<Q', 0xfeedface))
                self.return_from_hook(current, original_result)
            elif address == self.symbols['_printf']:
                calls['printf'] += 1
                self.return_from_hook(current)

        machine.hook_add(UC_HOOK_CODE, dispatch)
        initial_stack = stack_address + 0xf000
        machine.mem_write(initial_stack, struct.pack('<QQ', flags, returned_blob))
        for register, value in zip(
                (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                 UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5,
                 UC_ARM64_REG_X6, UC_ARM64_REG_X7),
                (vnode, platform, cpu_type, cpu_subtype, base_offset,
                 signature_pointer, len(signature), image_params)):
            machine.reg_write(register, value)
        machine.reg_write(UC_ARM64_REG_SP, initial_stack)
        machine.reg_write(UC_ARM64_REG_LR, stop_address)
        machine.emu_start(self.injection['native_ubc_cs_blob_add'], stop_address,
                          count=1000000)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop_address)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), initial_stack)
        calls['result'] = machine.reg_read(UC_ARM64_REG_X0)
        calls['entry'] = bytes(machine.mem_read(PATCH['TABLE_ADDRESS'], 88))
        calls['storage'] = bytes(machine.mem_read(storage_address, 0x1000))
        calls['returned_blob'] = struct.unpack(
            '<Q', machine.mem_read(returned_blob, 8))[0]
        calls['expected_original'] = (
            vnode, platform, cpu_type, cpu_subtype, base_offset,
            signature_pointer, len(signature), image_params, flags, returned_blob,
        )
        return calls

    def test_prepare_path_verifies_derives_protects_and_forwards_abi(self):
        data = bytes((index * 29 + 5) & 0xff for index in range(0x5000))
        calls = self.execute_prepare(data)
        self.assertEqual(calls['result'], 0)
        self.assertEqual(calls['original'], [calls['expected_original']])
        self.assertEqual(calls['returned_blob'], 0xfeedface)
        self.assertEqual(calls['alloc'], [(0xabcdef00, 0x1000),
                                          (0xabcdef00, 0x100000)])
        self.assertEqual(calls['read'], [{
            'operation': 0, 'vnode': calls['expected_original'][0],
            'length': len(data), 'position': 0x4000, 'segment': 2,
            'flags': 0, 'credential': 0x33334444, 'process': 0x55556666,
        }])
        self.assertEqual(calls['protect'], [
            (0xabcdef00, 0x400000, 0x401000, 1, 1),
        ])
        self.assertEqual(calls['free'], [(0x500000, 0x100000)])
        state, hash_size, vnode, base_offset, code_limit, allocation_size = \
            struct.unpack_from('<IIQqQQ', calls['entry'])
        hashes, hash_count = struct.unpack_from('<QQ', calls['entry'], 40)
        self.assertEqual((state, hash_size, vnode, base_offset, code_limit,
                          allocation_size, hashes, hash_count),
                         (2, 32, calls['expected_original'][0], 0x4000,
                          len(data), 0x1000, 0x400000, 5))
        expected = b''.join(
            hashlib.sha256(data[offset:offset + 4096]).digest()
            for offset in range(0, len(data), 4096)
        )
        self.assertEqual(calls['storage'][:len(expected)], expected)
        self.assertEqual(calls['printf'], 1)

    def test_original_failure_releases_unpublished_cache(self):
        data = bytes((index * 13 + 9) & 0xff for index in range(0x5000))
        calls = self.execute_prepare(data, original_result=85)
        self.assertEqual(calls['result'], 85)
        self.assertEqual(calls['original'], [calls['expected_original']])
        self.assertEqual(calls['free'], [(0x500000, 0x100000),
                                         (0x400000, 0x1000)])
        self.assertEqual(struct.unpack_from('<I', calls['entry'])[0], 0)
        self.assertEqual(calls['printf'], 0)

    def test_original_16k_mismatch_fails_before_blob_publication(self):
        signed = bytes((index * 7 + 1) & 0xff for index in range(0x5000))
        changed = bytearray(signed)
        changed[0x4321] ^= 1
        calls = self.execute_prepare(bytes(changed), signed_data=signed)
        self.assertEqual(calls['result'], 85)
        self.assertEqual(calls['original'], [])
        self.assertEqual(calls['protect'], [])
        self.assertEqual(calls['free'], [(0x500000, 0x100000),
                                         (0x400000, 0x1000)])
        self.assertEqual(struct.unpack_from('<I', calls['entry'])[0], 0)
        self.assertEqual(calls['printf'], 1)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', type=Path, required=True)
    ARGUMENTS, remaining = parser.parse_known_args()
    result = unittest.main(argv=[__file__, *remaining], exit=False).result
    raise SystemExit(not result.wasSuccessful())
