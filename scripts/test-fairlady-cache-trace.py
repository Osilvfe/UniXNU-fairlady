#!/usr/bin/env python3
"""Run the cache syscall and PID1 panic probes as actual ARM64 instructions."""

import argparse
import importlib.util
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn import arm64_const


DEVICE = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('mount_support', DEVICE / 'scripts/test-fairlady-mount-hook.py')
SUPPORT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(SUPPORT)
ARGUMENTS = None
STATE = 0xfffffff007bb9000
CAVE = 0xfffffff0073fd9a8
PANIC = 0xfffffff0076f1410


class CacheTraceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        SUPPORT.ARGUMENTS = ARGUMENTS
        SUPPORT.MountHookTest.setUpClass()
        cls.base = SUPPORT.MountHookTest
        cls.labels = SUPPORT.read_symbols(ARGUMENTS.cache_object)
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'cache.bin'
            subprocess.run(['llvm-objcopy', '-O', 'binary', str(ARGUMENTS.cache_object), str(output)], check=True)
            cls.code = output.read_bytes()

    def test_bounded_cave_and_actual_call_targets(self):
        self.assertLessEqual(len(self.code), 1624)
        offset = self.base.kernel_offset(CAVE)
        self.assertEqual(self.base.kernel[offset:offset + len(self.code)], self.code)
        self.assertEqual(self.base.kernel[offset + len(self.code):offset + 1624], bytes(1624 - len(self.code)))
        for address, name in ((0xfffffff0079fc5f0, 'trace_cache_syscall'),
                              (0xfffffff007a22cd4, 'trace_cache_panic')):
            branch = struct.unpack_from('<I', self.base.kernel, self.base.kernel_offset(address))[0]
            self.assertEqual(branch >> 26, 0x25)
            displacement = branch & 0x03ffffff
            if displacement & 0x02000000:
                displacement -= 0x04000000
            self.assertEqual(address + displacement * 4, CAVE + self.labels[name])

    def test_entire_formal_vector_and_return_code_matches_run35(self):
        if ARGUMENTS.baseline is None:
            self.skipTest('requires --baseline with the Run 35 kernel')
        baseline = ARGUMENTS.baseline.read_bytes()
        offset = self.base.kernel_offset(0xfffffff0073fe000)
        self.assertEqual(self.base.kernel[offset:offset + 8192], baseline[offset:offset + 8192])

    def test_native_unix_syscall_epilogue_returns_instead_of_leaving_via_thread_exception_return(self):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        epilogue, helper, control = 0xfffffff0078387e4, 0xfffffff0076f8bd8, 0xfffffff0071aa690
        stack, uthread, stop = 0x400000, 0x600000, 0x700000
        for address in (epilogue, helper, control, stack, uthread, stop):
            machine.mem_map(address & ~0xfff, 0x1000)
        for address, size in ((epilogue, 0x24), (helper, 0x18)):
            offset = self.base.kernel_offset(address)
            machine.mem_write(address, self.base.kernel[offset:offset + size])
        original_stack = stack + 0x800
        machine.mem_write(original_stack + 0x60, struct.pack('<QQ', 0x12345678, stop))
        machine.reg_write(arm64_const.UC_ARM64_REG_X19, uthread)
        machine.reg_write(arm64_const.UC_ARM64_REG_SP, original_stack)
        machine.emu_start(epilogue, stop, count=100)
        self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_PC), stop)
        self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_SP), original_stack + 0x70)

    def execute(self, events, pid=1, ready=True, copy_error=0, replay=False):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        registers = [getattr(arm64_const, f'UC_ARM64_REG_X{index}') for index in range(31)]
        stack, saved, process, user, stop = 0x400000, 0x500000, 0x600000, 0x601000, 0x700000
        machine.mem_map(CAVE & ~0xfff, 0x1000)
        machine.mem_write(CAVE, self.code)
        machine.mem_map(stack, 0x10000)
        machine.mem_map(saved, 0x1000)
        machine.mem_map(process, 0x2000)
        machine.mem_map(stop, 0x1000)
        machine.mem_map(STATE, 0x1000)
        machine.mem_write(STATE, bytes(64) + b'\xa5' * (4096 - 64))
        machine.mem_write(STATE, struct.pack('<I', int(ready)))
        functions = {self.base.symbols[name]: name for name in
            ('_proc_pid', '_unix_syscall', '_boot_progress_stage', '_copy_validate', '__bcopyinstr')}
        copyinstr = self.base.symbols['_copyinstr']
        for page in {address & ~0xfff for address in (*functions, copyinstr, PANIC)}:
            machine.mem_map(page, 0x1000)
        offset = self.base.kernel_offset(copyinstr)
        machine.mem_write(copyinstr, self.base.kernel[offset:offset + 0x7c])
        initial = {index: 0xabc000 + index * 16 for index in range(30)}
        initial.update({0: saved, 1: 0x602000, 2: process})
        original_stack = stack + 0xff00
        stack_arguments = bytes(range(64))
        machine.mem_write(original_stack, stack_arguments)
        messages, calls, copy_calls = [], [], []
        actual_return = 0xfacecafedeadbee1
        active = {}

        def cstring(address, limit=256):
            return bytes(machine.mem_read(address, limit)).split(b'\0', 1)[0].decode()

        def dispatch(current, address, size, context):
            if address == stop:
                current.emu_stop()
                return
            if address == PANIC:
                self.assertEqual([current.reg_read(registers[index]) for index in range(8)],
                                 [initial[index] for index in range(8)])
                current.emu_stop()
                return
            if address == copyinstr:
                source, destination, limit, length = [current.reg_read(registers[index]) for index in range(4)]
                self.assertEqual(source, user)
                self.assertEqual(limit, 128)
                self.assertEqual(destination, current.reg_read(arm64_const.UC_ARM64_REG_SP) + 128)
                self.assertEqual(length, destination + 128)
                self.assertEqual(length % 8, 0)
                copy_calls.append((source, destination, limit, length))
            name = functions.get(address)
            if name is None:
                return
            self.assertEqual(current.reg_read(arm64_const.UC_ARM64_REG_SP) % 16, 0)
            result = 0
            if name == '_proc_pid':
                self.assertEqual(current.reg_read(registers[0]), process)
                result = pid
            elif name == '_copy_validate':
                result = copy_error
            elif name == '__bcopyinstr':
                source, destination, limit, length = [current.reg_read(registers[index]) for index in range(4)]
                payload = cstring(source).encode() + b'\0'
                copied = min(len(payload), limit)
                current.mem_write(destination, payload[:copied])
                current.mem_write(length, struct.pack('<Q', copied))
                result = 0 if len(payload) <= limit else 36
            elif name == '_unix_syscall':
                self.assertEqual([current.reg_read(registers[index]) for index in range(8)],
                                 [initial[index] for index in range(8)])
                self.assertEqual(bytes(current.mem_read(saved, 512)), active['before'])
                current.mem_write(saved + 8, struct.pack('<Q', active.get('result', 0)))
                current.mem_write(saved + 0x110, struct.pack('<I', 0x40000000 | (int(active.get('error', False)) << 29)))
                active['after'] = bytes(current.mem_read(saved, 512))
                calls.append(active['number'])
                result = actual_return
            elif name == '_boot_progress_stage':
                messages.append(cstring(current.reg_read(registers[0]), 80))
            for index in range(1, 19):
                current.reg_write(registers[index], 0x76540000 + index)
            current.reg_write(registers[0], result)
            current.reg_write(arm64_const.UC_ARM64_REG_PC, current.reg_read(arm64_const.UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)

        def prepare_registers():
            for index, value in initial.items():
                machine.reg_write(registers[index], value)
            machine.reg_write(arm64_const.UC_ARM64_REG_SP, original_stack)
            machine.reg_write(arm64_const.UC_ARM64_REG_LR, stop)

        def assert_preserved():
            self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_SP), original_stack)
            self.assertEqual(bytes(machine.mem_read(original_stack, 64)), stack_arguments)
            for index in range(19, 30):
                self.assertEqual(machine.reg_read(registers[index]), initial[index])
            self.assertEqual(bytes(machine.mem_read(STATE + 704, 4096 - 704)), b'\xa5' * (4096 - 704))

        for event in events:
            active = dict(event)
            machine.mem_write(saved, bytes(512))
            arguments = [0] * 8
            number = active['number']
            if number in (5, 398):
                arguments[0] = user
            elif number in (463, 218):
                arguments[:2] = (9, user)
            elif number == 92:
                arguments[:2] = (active.get('fd', 3), active.get('command', 97))
            elif number in (6, 399, 339, 153):
                arguments[0] = active.get('fd', 3)
            elif number == 197:
                arguments[4] = active.get('fd', 3)
            machine.mem_write(user, active.get('path', 'dyld_shared_cache_arm64').encode() + b'\0')
            machine.mem_write(saved, struct.pack('<II', 21, 68))
            machine.mem_write(saved + 8, struct.pack('<8Q', *arguments))
            machine.mem_write(saved + 0x88, struct.pack('<Q', number))
            active['before'] = bytes(machine.mem_read(saved, 512))
            prepare_registers()
            machine.emu_start(CAVE + self.labels['trace_cache_syscall'], stop + 4, count=20000)
            self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_PC), stop)
            self.assertEqual(machine.reg_read(registers[0]), actual_return)
            self.assertEqual(bytes(machine.mem_read(saved, 512)), active['after'])
            assert_preserved()
        self.assertEqual(calls, [event['number'] for event in events])
        recorded = list(messages)
        if replay:
            prepare_registers()
            machine.emu_start(CAVE + self.labels['trace_cache_panic'], stop + 4, count=20000)
            self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_PC), PANIC)
            self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_LR), stop)
            assert_preserved()
            self.assertEqual(messages[len(recorded):], recorded[-8:] if recorded else ['cache trace empty'])
        return recorded, struct.unpack('<I', machine.mem_read(STATE + 16, 4))[0], copy_calls

    def test_cache_open_error_and_actual_copyinstr_abi(self):
        messages, count, copies = self.execute([{'number': 5, 'result': 2, 'error': True}], replay=True)
        self.assertEqual(messages, ['cache open dyld_shared_cache_arm64 ret=0x0000000000000002 C=1'])
        self.assertEqual(count, 1)
        self.assertEqual(len(copies), 1)

    def test_openat_and_protected_open_keep_relative_names(self):
        for number in (218, 463):
            with self.subTest(number=number):
                messages, count, copies = self.execute([{'number': number, 'path': 'dyld_shared_cache_arm64.01', 'result': 4}])
                self.assertEqual(messages, ['cache openat dyld_shared_cache_arm64.01 ret=0x0000000000000004 C=0'])

    def test_long_directory_name_fits_a_single_eighty_byte_stage(self):
        path = '/private/preboot/System/Library/Caches/com.apple.dyld'
        messages, count, copies = self.execute([{'number': 5, 'path': path, 'result': 3}])
        self.assertEqual(messages, [f'cache open {path[:32]} ret=0x0000000000000003 C=0'])
        self.assertLess(len(messages[0]), 80)

    def test_signature_shared_region_check_and_map_results(self):
        messages, count, copies = self.execute([
            {'number': 294, 'result': 22, 'error': True},
            {'number': 92, 'result': 0},
            {'number': 536, 'result': 1, 'error': True},
        ], replay=True)
        self.assertEqual(messages, ['cache check ret=0x0000000000000016 C=1',
            'cache signature ret=0x0000000000000000 C=0', 'cache map ret=0x0000000000000001 C=1'])

    def test_pread_fstat_and_mmap_follow_the_latest_cache_descriptor(self):
        messages, count, copies = self.execute([
            {'number': 5, 'result': 7},
            {'number': 339, 'fd': 7}, {'number': 153, 'fd': 7, 'result': 0x4000},
            {'number': 197, 'fd': 7, 'result': 0x180004000}, {'number': 153, 'fd': 8},
        ])
        self.assertEqual(messages[1:], ['cache fstat ret=0x0000000000000000 C=0',
            'cache pread ret=0x0000000000004000 C=0', 'cache mmap ret=0x0000000180004000 C=0'])
        self.assertEqual(count, 4)

    def test_unrelated_paths_syscalls_and_fcntl_commands_are_ignored(self):
        messages, count, copies = self.execute([
            {'number': 5, 'path': '/usr/lib/libSystem.B.dylib'},
            {'number': 92, 'command': 1}, {'number': 20}, {'number': 339},
        ], replay=True)
        self.assertEqual(messages, [])
        self.assertEqual(count, 0)

    def test_anonymous_mmap_and_reused_closed_descriptors_are_not_cache_events(self):
        for close_number in (6, 399):
            with self.subTest(close_number=close_number):
                messages, count, copies = self.execute([
                    {'number': 197, 'fd': 0xffffffffffffffff, 'result': 0x180000000},
                    {'number': 5, 'result': 7}, {'number': close_number, 'fd': 7},
                    {'number': 153, 'fd': 7, 'result': 100},
                ])
                self.assertEqual(messages, ['cache open dyld_shared_cache_arm64 ret=0x0000000000000007 C=0'])
                self.assertEqual(count, 1)

    def test_other_processes_and_unarmed_state_never_read_the_user_path(self):
        for settings in ({'pid': 2}, {'ready': False}):
            with self.subTest(settings=settings):
                messages, count, copies = self.execute([{'number': 5}], replay=True, **settings)
                self.assertEqual((messages, count, copies), ([], 0, []))

    def test_copy_error_and_truncation_do_not_replace_the_original_syscall(self):
        for path, error in (('dyld_shared_cache_arm64', 14), ('dyld' + 'x' * 200, 0)):
            with self.subTest(error=error):
                messages, count, copies = self.execute([{'number': 5, 'path': path}], copy_error=error)
                self.assertEqual(messages, [])
                self.assertEqual(count, 0)
                self.assertEqual(len(copies), 1)

    def test_ring_replays_the_latest_eight_records_in_order(self):
        events = [{'number': 463, 'path': f'dyld_shared_cache_arm64.{index:02}', 'result': index + 3}
                  for index in range(12)]
        messages, count, copies = self.execute(events, replay=True)
        self.assertEqual(len(messages), 12)
        self.assertEqual(count, 12)

    def test_record_budget_stops_at_128_without_stopping_syscalls(self):
        messages, count, copies = self.execute([{'number': 536}] * 132, replay=True)
        self.assertEqual(len(messages), 128)
        self.assertEqual(count, 128)

    def test_empty_panic_preserves_all_arguments_and_the_variadic_stack(self):
        self.execute([], replay=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', type=Path, default=DEVICE / 'out/fairlady/kernel/kernel.prelinked.macho')
    parser.add_argument('--object', type=Path, default=Path('/tmp/mount_hook.o'))
    parser.add_argument('--cache-object', type=Path, default=Path('/tmp/cache_hook.o'))
    parser.add_argument('--baseline', type=Path)
    ARGUMENTS, remaining = parser.parse_known_args()
    unittest.main(argv=[__file__, *remaining])
