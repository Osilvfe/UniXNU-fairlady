#!/usr/bin/env python3
"""Exercise the assembled SystemOS hook with clobbered ARM64 caller registers."""

import argparse
import hashlib
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from unicorn import Uc, UcError, UC_ARCH_ARM64, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP
from unicorn import arm64_const


DEVICE = Path(__file__).resolve().parents[1]
ARGUMENTS = None
TRACE_STATE = 0xfffffff007bb9000


def read_symbols(path):
    output = subprocess.check_output(['llvm-nm', '--defined-only', str(path)], text=True)
    return {
        fields[2]: int(fields[0], 16)
        for line in output.splitlines()
        if len(fields := line.split()) == 3
    }


class MountHookTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.symbols = read_symbols(ARGUMENTS.kernel)
        cls.labels = read_symbols(ARGUMENTS.object)
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / 'hook.bin'
            subprocess.run(['llvm-objcopy', '-O', 'binary', str(ARGUMENTS.object), str(binary)], check=True)
            cls.hook = binary.read_bytes()
        cls.kernel = ARGUMENTS.kernel.read_bytes()
        command_offset = 32
        cls.segments = []
        cls.virtual_segments = []
        for command_index in range(struct.unpack_from('<I', cls.kernel, 16)[0]):
            command, size = struct.unpack_from('<II', cls.kernel, command_offset)
            if command == 0x19:
                address, virtual_size, file_offset, file_size = struct.unpack_from(
                    '<QQQQ', cls.kernel, command_offset + 24)
                cls.segments.append((address, file_offset, file_size))
                name = cls.kernel[command_offset + 8:command_offset + 24].rstrip(b'\0').decode()
                if name in ('__TEXT', '__DATA_CONST', '__TEXT_EXEC', '__KLD', '__LASTDATA_CONST',
                            '__KLDDATA', '__DATA', '__BOOTDATA'):
                    cls.virtual_segments.append((address, virtual_size, file_offset, file_size))
            command_offset += size

    @classmethod
    def kernel_offset(cls, address):
        for base, offset, size in cls.segments:
            if base <= address < base + size:
                return offset + address - base
        raise ValueError(f'Unmapped kernel address {address:#x}')

    def test_hook_bytes_and_branch_targets_match_the_kernel(self):
        kernel = self.kernel
        cave = 0xfffffff007a6e9c0
        offset = self.kernel_offset(cave)
        self.assertLessEqual(len(self.hook), 5712)
        self.assertEqual(kernel[offset:offset + len(self.hook)], self.hook)
        sites = (
            (0xfffffff00748dc7c, 'trace_coveredvp'),
            (0xfffffff00748e1c0, 'trace_filesystem'),
            (0xfffffff00748ea60, 'trace_device_open'),
            (0xfffffff00748e87c, 'trace_setmounting'),
            (0xfffffff00748e9f0, 'trace_device_busy'),
            (0xfffffff0076e9014, 'trace_exec_cloneproc'),
            (0xfffffff0076e906c, 'trace_exec_activate'),
            (0xfffffff0076e90f4, 'trace_exec_switch_task'),
            (0xfffffff0076e91f4, 'trace_exec_signature'),
            (0xfffffff0076e4504, 'trace_exec_load_machfile'),
            (0xfffffff0076e4ab8, 'trace_exec_copyout_strings'),
            (0xfffffff0076e970c, 'hook_systemos_mount_and_execve'),
            (0xfffffff0073ff8ac, 'trace_user_return'),
            (0xfffffff0079fc2dc, 'trace_user_exception'),
            (0xfffffff0073ff834, 'trace_user_bootstrap'),
            (0xfffffff0073ff8f4, 'trace_user_restore'),
        )
        for site, label in sites:
            with self.subTest(label=label):
                branch = struct.unpack_from('<I', kernel, self.kernel_offset(site))[0]
                self.assertEqual(branch >> 26, 0x05 if label == 'trace_user_restore' else 0x25)
                displacement = branch & 0x03ffffff
                if displacement & 0x02000000:
                    displacement -= 0x04000000
                self.assertEqual(site + displacement * 4, cave + self.labels[label])
        resume = self.labels['user_restore_resume']
        branch = struct.unpack_from('<I', self.hook, resume)[0]
        self.assertEqual(branch >> 26, 0x05)
        displacement = branch & 0x03ffffff
        if displacement & 0x02000000:
            displacement -= 0x04000000
        self.assertEqual(cave + resume + displacement * 4, 0xfffffff0073ff900)
        self.assertEqual(kernel[self.kernel_offset(0xfffffff0073fe000):self.kernel_offset(0xfffffff0073fe000) + 4],
                         bytes.fromhex('00040014'))
        self.assertEqual(kernel[self.kernel_offset(0xfffffff0079ae978):self.kernel_offset(0xfffffff0079ae978) + 4],
                         bytes.fromhex('ff010e6b'))
        self.assertEqual(kernel[self.kernel_offset(0xfffffff0079b1984):self.kernel_offset(0xfffffff0079b1984) + 4],
                         bytes.fromhex('1f2003d5'))
        for address, expected in ((0xfffffff0079fc800, '4fb2e797'), (0xfffffff0079fc830, '9f2de597')):
            offset = self.kernel_offset(address)
            self.assertEqual(kernel[offset:offset + 4], bytes.fromhex(expected))

    def test_complete_native_console_functions_match_the_verified_original(self):
        for name, size, expected in (
            ('_boot_progress_stage', 276, 'b74189eb600d162c894f11839a98be0a46cd041d727f03920633f95e505c63fb'),
            ('_putc_raw', 1156, '769150c7016f77f078d33f5693eb148e22e1bbc812cbcf11ff37a69643ecc9cf'),
        ):
            with self.subTest(name=name):
                offset = self.kernel_offset(self.symbols[name])
                self.assertEqual(hashlib.sha256(self.kernel[offset:offset + size]).hexdigest(), expected)
        self.assertNotIn('trace_numbered_stage', self.labels)
        self.assertNotIn('trace_console_scroll', self.labels)

    def test_copyin_fault_instruction_and_unrelated_startup_instructions_remain_unchanged(self):
        for address, expected in (
            (0xfffffff0074074cc, '0310c1a8'),
            (0xfffffff007403380, '001018d5'),
            (0xfffffff007403398, '1f0001eb'),
            (0xfffffff00740339c, '01000054'),
            (0xfffffff0074033c8, '401018d5'),
        ):
            with self.subTest(address=address):
                offset = self.kernel_offset(address)
                self.assertEqual(self.kernel[offset:offset + 4], bytes.fromhex(expected))

    def test_span_compatibility_changes_only_bit_23_and_updates_both_startup_constants(self):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        writer = self.kernel_offset(0xfffffff007403370)
        checker = self.kernel_offset(0xfffffff007403388)
        instructions = self.kernel[writer:writer + 16] + self.kernel[checker:checker + 24]
        code = 0x100000
        machine.mem_map(code, 0x1000)
        machine.mem_write(code, instructions)
        machine.reg_write(arm64_const.UC_ARM64_REG_X0, 0x123456789abcdef0)
        machine.reg_write(arm64_const.UC_ARM64_REG_X1, 0xfedcba9876543210)
        machine.emu_start(code, code + len(instructions), count=30)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), code + len(instructions))
        for register in (arm64_const.UC_ARM64_REG_X0, arm64_const.UC_ARM64_REG_X1):
            value = machine.reg_read(register)
            self.assertEqual(value, 0x34d4593d)
            self.assertEqual(value ^ 0x3454593d, 1 << 23)

    def test_compatibility_fix_does_not_change_the_verified_non_pan_copyio_functions(self):
        for name, size, expected in (
            ('_copyin', 116, '186bfab4e9b595f2f3ff0f2da0f2ec30eaece7067ad28b9d03fa2f85facc8748'),
            ('_copyout', 124, 'e818f4af7be161a56d6a33c39c07caa072ee13462dd1f167e746e38c65fa2380'),
        ):
            with self.subTest(name=name):
                offset = self.kernel_offset(self.symbols[name])
                self.assertEqual(hashlib.sha256(self.kernel[offset:offset + size]).hexdigest(), expected)

    def test_patcher_rejects_unknown_copyio_before_writing_the_kernel(self):
        for name in ('_copyin', '_copyout'):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                changed = bytearray(self.kernel)
                changed[self.kernel_offset(self.symbols[name])] ^= 1
                path = Path(directory) / 'changed.macho'
                path.write_bytes(changed)
                result = subprocess.run([sys.executable, str(DEVICE / 'scripts/patch-fairlady-kernel.py'), str(path)],
                    text=True, capture_output=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('PAN compatibility requires the verified non-PAN copyio build', result.stderr)
                self.assertEqual(path.read_bytes(), changed)

    def test_run36_changes_only_the_verified_padding_caves_and_trace_calls_from_run35(self):
        if ARGUMENTS.baseline is None:
            self.skipTest('requires --baseline with the Run 35 kernel')
        baseline = ARGUMENTS.baseline.read_bytes()
        self.assertEqual(len(baseline), len(self.kernel))
        previous = 0
        for address, size in (
            (0xfffffff0073fd9a8, 1624),
            (0xfffffff0079fc5f0, 4),
            (0xfffffff0079fc800, 4),
            (0xfffffff0079fc830, 4),
            (0xfffffff007a22cd4, 4),
            (0xfffffff007a6e9c0, 5712),
        ):
            offset = self.kernel_offset(address)
            self.assertEqual(baseline[previous:offset], self.kernel[previous:offset])
            previous = offset + size
        self.assertEqual(baseline[previous:], self.kernel[previous:])

    def execute(self, mount_result, copyout_failure=None, existing_cache=(), cache_after_mount=True,
                root_device=None, exec_result=0x5a, exec_path='/sbin/launchd', path_copy_error=0):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        registers = [getattr(arm64_const, f'UC_ARM64_REG_X{index}') for index in range(31)]
        code, stack, scratch, process, arguments, stop = 0x100000, 0x400000, 0x500000, 0x600000, 0x601000, 0x700000
        machine.mem_map(code, 0x4000)
        machine.mem_write(code, self.hook)
        machine.mem_map(stack, 0x10000)
        machine.mem_map(scratch, 0x2000)
        machine.mem_map(process, 0x2000)
        machine.mem_map(stop, 0x1000)
        machine.mem_map(TRACE_STATE, 0x1000)
        machine.mem_write(TRACE_STATE + 16, struct.pack('<4I', 0x1234, 9, 9, 9))
        machine.mem_map(0x1000, 0x1000)
        machine.mem_write(0x1111, exec_path.encode() + b'\0')
        functions = {
            self.symbols[name]: name for name in (
                '_copyout', '_mount', '_boot_progress_stage', '_IOSleep',
                '_commpage_update_dyld_flags', '___mac_execve',
                '_vfs_context_current', '_vnode_lookup', '_vnode_put',
                '_strncmp', '_copy_validate', '__bcopyinstr',
            )
        }
        copyinstr = self.symbols['_copyinstr']
        pages = {address & ~0xfff for address in functions}
        pages.add(copyinstr & ~0xfff)
        pages.update(self.symbols[name] & ~0xfff for name in ('_rootvnode', '_dyld_flags'))
        for page in pages:
            machine.mem_map(page, 0x1000)
        offset = self.kernel_offset(copyinstr)
        machine.mem_write(copyinstr, self.kernel[offset:offset + 0x7c])
        initial_stack = stack + 0xff00
        initial_saved = {index: 0xabc000 + index * 16 for index in range(19, 30)}
        for index, value in initial_saved.items():
            machine.reg_write(registers[index], value)
        machine.reg_write(UC_ARM64_REG_SP, initial_stack)
        machine.reg_write(UC_ARM64_REG_LR, stop)
        machine.reg_write(registers[0], process)
        machine.reg_write(registers[1], arguments)
        machine.reg_write(registers[2], scratch)
        machine.mem_write(arguments, struct.pack('<4Q', 0x1111, 0x2222, 0x3333, 0x4444))
        if root_device:
            machine.mem_write(self.symbols['_rootvnode'], struct.pack('<Q', process + 0x200))
            machine.mem_write(process + 0x200 + 0xd8, struct.pack('<Q', process + 0x400))
            machine.mem_write(process + 0x400 + 0x4e4, root_device.encode() + b'\0')
        mounts, copies, messages, executions = [], [], [], []
        length_outputs = []
        available = set(existing_cache)

        def cstring(address):
            return bytes(machine.mem_read(address, 256)).split(b'\0', 1)[0].decode()

        def dispatch(current, address, size, context):
            if address == stop:
                current.emu_stop()
                return
            if address == copyinstr:
                source, destination, limit, copied = [current.reg_read(registers[index]) for index in range(4)]
                self.assertEqual(source, 0x1111)
                self.assertEqual(limit, 128)
                self.assertGreaterEqual(copied, destination + limit)
                self.assertLess(copied + 8, current.reg_read(UC_ARM64_REG_SP) + 176)
                self.assertEqual(copied % 8, 0)
                length_outputs.append(copied)
            name = functions.get(address)
            if name is None:
                return
            values = [current.reg_read(registers[index]) for index in range(4)]
            result = 0
            if name == '_copyout':
                source, destination, length = values[:3]
                self.assertLessEqual(length, 0x150)
                payload = bytes(current.mem_read(source, length))
                copies.append((destination - scratch, payload))
                if destination - scratch == copyout_failure:
                    result = 14
                else:
                    current.mem_write(destination, payload)
            elif name == '_copy_validate':
                self.assertEqual(values[0], 0x1111)
                self.assertEqual(values[2:], [128, 1])
                self.assertEqual(struct.unpack('<Q', current.mem_read(length_outputs[-1], 8))[0], 0)
                result = path_copy_error
            elif name == '__bcopyinstr':
                source, destination, limit, actual = values
                payload = cstring(source).encode() + b'\0'
                copied = min(len(payload), limit)
                current.mem_write(destination, payload[:copied])
                current.mem_write(actual, struct.pack('<Q', copied))
                result = 0 if len(payload) <= limit else 63
            elif name == '_mount':
                self.assertEqual(values[0], process)
                filesystem, mountpoint, flags, data = struct.unpack('<4Q', current.mem_read(values[1], 32))
                payload = bytes(current.mem_read(data, 0x150))
                device = cstring(struct.unpack_from('<Q', payload)[0])
                target = cstring(mountpoint)
                self.assertEqual(cstring(filesystem), 'apfs')
                self.assertEqual(struct.unpack_from('<Q', payload, 8)[0], 1)
                self.assertEqual(struct.unpack_from('<H', payload, 16)[0], 1)
                self.assertEqual(struct.unpack_from('<3I', payload, 0x144), (99, 99, 0))
                self.assertEqual(flags, 0x21 if target == '/' else 1)
                mounts.append((device, target))
                result = mount_result(device, target)
                if result == 0 and cache_after_mount:
                    available.add(target)
            elif name == '_vfs_context_current':
                result = process + 0x900
            elif name == '_vnode_lookup':
                suffix = '/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64'
                path = cstring(values[0])
                self.assertTrue(path.endswith(suffix))
                self.assertEqual(values[1], 0)
                self.assertEqual(values[3], process + 0x900)
                target = path[:-len(suffix)] or '/'
                if target in available:
                    current.mem_write(values[2], struct.pack('<Q', process + 0x800))
                else:
                    result = 2
            elif name == '_vnode_put':
                self.assertEqual(values[0], process + 0x800)
            elif name == '_strncmp':
                length = values[2]
                self.assertLess(length, 32)
                result = int(bytes(current.mem_read(values[0], length)) != bytes(current.mem_read(values[1], length)))
            elif name == '_boot_progress_stage':
                messages.append(cstring(values[0]))
            elif name == '___mac_execve':
                self.assertEqual(values[:2], [process, arguments])
                self.assertEqual(struct.unpack('<4I', current.mem_read(TRACE_STATE, 16)), (1, 0, 0, 0))
                self.assertEqual(struct.unpack('<4I', current.mem_read(TRACE_STATE + 16, 16)), (0, 0, 0, 0))
                self.assertEqual(len(length_outputs), 1)
                expected_length = 0 if path_copy_error else min(len(exec_path.encode()) + 1, 128)
                self.assertEqual(struct.unpack('<Q', current.mem_read(length_outputs[0], 8))[0], expected_length)
                executions.append(struct.unpack('<4Q', current.mem_read(arguments, 32)))
                result = exec_result & 0xffffffffffffffff
            for index in range(1, 19):
                current.reg_write(registers[index], 0x76540000 + index)
            current.reg_write(registers[0], result)
            current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)
        machine.emu_start(code, stop + 4, count=100000)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), initial_stack)
        self.assertEqual(machine.reg_read(registers[0]), exec_result & 0xffffffffffffffff)
        for index, value in initial_saved.items():
            self.assertEqual(machine.reg_read(registers[index]), value)
        self.assertEqual(len(executions), 1)
        self.assertEqual(executions[0][:2], (0x1111, 0x2222))
        for offset, payload in copies:
            if offset in (0x100, 0x120, 0x160, 0x400, 0x600):
                self.assertEqual(payload[-1:], b'\0')
                self.assertNotIn(b'\0', payload[:-1])
        return machine, mounts, copies, messages, executions[0]

    def assert_environment(self, machine, execution, target):
        self.assertEqual(execution[2:], (0x500500, 0))
        vector = struct.unpack('<3Q', machine.mem_read(0x500500, 24))
        self.assertEqual(vector, (0x500400, 0x500600, 0))
        prefix = target.rstrip('/')
        self.assertEqual(bytes(machine.mem_read(vector[0], 128)).split(b'\0', 1)[0].decode(),
                         f'DYLD_SHARED_CACHE_DIR={prefix}/System/Library/Caches/com.apple.dyld')
        self.assertEqual(bytes(machine.mem_read(vector[1], 128)).split(b'\0', 1)[0].decode(),
                         f'DYLD_FALLBACK_LIBRARY_PATH={prefix}/usr/lib')

    def test_mnt1_success_preserves_abi_and_uses_data_mode(self):
        machine, mounts, copies, messages, execution = self.execute(lambda device, target: 0 if target == '/mnt1' else 1)
        self.assertEqual(mounts[-1], ('/dev/disk3s1', '/mnt1'))
        self.assert_environment(machine, execution, '/mnt1')
        self.assertIn('DYLD_SHARED_CACHE_DIR injected into PID 1', messages)

    def test_union_success_uses_separate_syscall_and_apfs_flags(self):
        machine, mounts, copies, messages, execution = self.execute(lambda device, target: 0 if target == '/' else 1)
        self.assert_environment(machine, execution, '/')
        self.assertIn('/dev/disk3s1 /private/preboot err=0x01', messages)

    def test_preboot_success_copies_complete_environment_strings(self):
        machine, mounts, copies, messages, execution = self.execute(lambda device, target: 0 if target == '/private/preboot' else 1)
        self.assert_environment(machine, execution, '/private/preboot')
        self.assertEqual(mounts, [('/dev/disk3s1', '/private/preboot')])

    def test_missing_devices_leave_environment_empty(self):
        machine, mounts, copies, messages, execution = self.execute(lambda device, target: 2)
        self.assertEqual(len(mounts), 24)
        self.assertEqual(execution[2:], (0, 0))
        self.assertTrue(all(offset not in (0x400, 0x500, 0x600) for offset, payload in copies))
        self.assertFalse(any('injected into PID' in message for message in messages))

    def test_mount_errors_identify_device_target_and_errno(self):
        machine, mounts, copies, messages, execution = self.execute(lambda device, target: 1)
        self.assertEqual(execution[2:], (0, 0))
        self.assertIn('/dev/disk3s1 /mnt1 err=0x01', messages)
        self.assertIn('/dev/disk3s1 / err=0x01', messages)
        self.assertIn('/dev/disk3s1 /private/preboot err=0x01', messages)

    def test_request_copyout_failure_prevents_mount(self):
        for offset in (0x100, 0x120, 0x160, 0x200):
            with self.subTest(offset=offset):
                machine, mounts, copies, messages, execution = self.execute(lambda device, target: 0, offset)
                self.assertEqual(mounts, [])
                self.assertEqual(execution[2:], (0, 0))
                self.assertIn('/dev/disk3s1 /mnt1 err=0x0e', messages)

    def test_environment_copyout_failure_preserves_exec_arguments(self):
        for offset in (0x400, 0x500, 0x600):
            with self.subTest(offset=offset):
                machine, mounts, copies, messages, execution = self.execute(lambda device, target: 0, offset)
                self.assertEqual(execution[2:], (0, 0))
                self.assertIn('env copyout err=0x0e', messages)
                self.assertFalse(any('injected into PID' in message for message in messages))

    def test_existing_cache_is_reused_without_mounting(self):
        for target in ('/private/preboot', '/', '/mnt1'):
            with self.subTest(target=target):
                machine, mounts, copies, messages, execution = self.execute(
                    lambda device, target: 16, existing_cache=(target,))
                self.assertEqual(mounts, [])
                self.assert_environment(machine, execution, target)
                self.assertIn('existing dyld cache reused', messages)

    def test_mount_success_without_cache_does_not_publish_environment(self):
        machine, mounts, copies, messages, execution = self.execute(
            lambda device, target: 0, cache_after_mount=False)
        self.assertEqual(mounts, [('/dev/disk3s1', '/private/preboot')])
        self.assertEqual(execution[2:], (0, 0))
        self.assertIn('cache-missing vnode_lookup err=0x02', messages)
        self.assertFalse(any('injected into PID' in message for message in messages))

    def test_root_volume_and_its_container_are_not_mount_candidates(self):
        machine, mounts, copies, messages, execution = self.execute(
            lambda device, target: 16, root_device='/dev/disk1s1')
        self.assertEqual(len(mounts), 18)
        self.assertTrue(all(device not in ('/dev/disk1', '/dev/disk1s1') for device, target in mounts))
        self.assertIn(('/dev/disk3s1', '/private/preboot'), mounts)

    def test_exec_paths_and_full_width_status_preserve_return_semantics(self):
        for path in ('/sbin/launchd', '/usr/appleinternal/sbin/launchd.development'):
            for result in (0, 2, 8, 13, 14, 85, -1, -2, 0x80000001):
                with self.subTest(path=path, result=result):
                    machine, mounts, copies, messages, execution = self.execute(
                        lambda device, target: 16, existing_cache=('/private/preboot',),
                        exec_result=result, exec_path=path)
                    self.assertEqual(messages[-2:], [f'PID1 exec {path}',
                        f'PID1 __mac_execve ret=0x{result & 0xffffffff:08x}'])

    def test_exec_path_copy_failure_does_not_replace_exec_result(self):
        machine, mounts, copies, messages, execution = self.execute(
            lambda device, target: 16, existing_cache=('/private/preboot',), path_copy_error=14)
        self.assertEqual(messages[-2:], ['PID1 path copyinstr ret=0x0000000e',
                                       'PID1 __mac_execve ret=0x0000005a'])

    def test_native_copyinstr_reproduces_run28_null_length_pointer_fault(self):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        address = self.symbols['_copyinstr']
        offset = self.kernel_offset(address)
        machine.mem_map(address & ~0xfff, 0x1000)
        machine.mem_write(address, self.kernel[offset:offset + 0x7c])
        machine.mem_map(0x400000, 0x10000)
        machine.reg_write(UC_ARM64_REG_SP, 0x40ff00)
        machine.reg_write(arm64_const.UC_ARM64_REG_X3, 0)
        with self.assertRaises(UcError):
            machine.emu_start(address, address + 0x7c, count=100)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), 0xfffffff0079fa488)

    def test_native_copyinstr_maximum_path_does_not_overlap_length_or_frame(self):
        path = '/' + 'a' * 126
        machine, mounts, copies, messages, execution = self.execute(
            lambda device, target: 16, existing_cache=('/private/preboot',), exec_path=path)
        self.assertEqual(messages[-2:], [f'PID1 exec {path}', 'PID1 __mac_execve ret=0x0000005a'])

    def test_native_copyinstr_truncation_logs_error_and_still_calls_exec(self):
        machine, mounts, copies, messages, execution = self.execute(
            lambda device, target: 16, existing_cache=('/private/preboot',), exec_path='/' + 'a' * 127)
        self.assertEqual(messages[-2:], ['PID1 path copyinstr ret=0x0000003f',
                                       'PID1 __mac_execve ret=0x0000005a'])

    def native_console(self, width, height, stride):
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        base = min(segment[0] for segment in self.virtual_segments)
        end = max(segment[0] + segment[1] for segment in self.virtual_segments)
        machine.mem_map(base, end - base)
        for address, virtual_size, offset, size in self.virtual_segments:
            if size:
                machine.mem_write(address, self.kernel[offset:offset + size])
        framebuffer, stack, message, stop = 0x40000000, 0x50000000, 0x60000000, 0x70000000
        machine.mem_map(framebuffer, (stride * height * 4 + 0xfff) & ~0xfff)
        machine.mem_map(stack, 0x10000)
        machine.mem_map(message, 0x1000)
        machine.mem_map(stop, 0x1000)
        for name, value, layout in (
            ('_framebuffer', framebuffer, '<Q'), ('_width', width, '<I'),
            ('_height', height, '<I'), ('_stride', stride, '<I'), ('_row', 4, '<I')):
            machine.mem_write(self.symbols[name], struct.pack(layout, value))
        machine.reg_write(arm64_const.UC_ARM64_REG_PSTATE, 0x3c5)
        machine.reg_write(UC_ARM64_REG_SP, stack + 0xff00)
        machine.reg_write(UC_ARM64_REG_LR, stop)
        return machine, framebuffer, stack, message, stop

    def test_fullscreen_wrap_clears_only_next_row_without_reading_framebuffer(self):
        registers = [getattr(arm64_const, f'UC_ARM64_REG_X{index}') for index in range(31)]
        for width, stride, height in ((16, 16, 2640), (16, 17, 966), (17, 19, 510), (16, 16, 252)):
            with self.subTest(width=width, stride=stride, height=height):
                machine, framebuffer, stack, message, stop = self.native_console(width, height, stride)
                length = stride * height * 4
                original = b''.join(bytes([pixel_row // 42]) * (stride * 4) for pixel_row in range(height))
                machine.mem_write(framebuffer, original)
                machine.mem_write(self.symbols['_row'], struct.pack('<I', height // 42 - 1))
                reads = []
                machine.hook_add(UC_HOOK_MEM_READ, lambda current, access, address, size, value, context:
                    reads.append((address, size)), begin=framebuffer, end=framebuffer + length - 1)
                initial = {index: 0xabc000 + index * 16 for index in range(31)}
                for index, value in initial.items():
                    machine.reg_write(registers[index], value)
                machine.reg_write(UC_ARM64_REG_SP, stack + 0xff00)
                machine.reg_write(UC_ARM64_REG_LR, stop)
                machine.reg_write(registers[0], 10)
                machine.emu_start(self.symbols['_putc_raw'], stop, count=1000000)
                self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
                expected = bytearray(original)
                for pixel_row in range(4 * 42, 5 * 42):
                    offset = pixel_row * stride * 4
                    expected[offset:offset + width * 4] = bytes.fromhex('000000ff') * width
                self.assertEqual(bytes(machine.mem_read(framebuffer, length)), expected)
                self.assertEqual(reads, [])
                self.assertEqual(struct.unpack('<I', machine.mem_read(self.symbols['_row'], 4))[0], 4)
                self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
                self.assertEqual(machine.reg_read(UC_ARM64_REG_LR), stop)
                for index in range(19, 30):
                    self.assertEqual(machine.reg_read(registers[index]), initial[index])

    def test_native_stages_preserve_messages_across_fullscreen_wrap(self):
        machine, framebuffer, stack, message, stop = self.native_console(480, 252, 481)
        machine.mem_write(message, b'probe\0')
        machine.mem_write(TRACE_STATE, b'\xa5' * 32)
        reads = []
        private_reads = []
        machine.hook_add(UC_HOOK_MEM_READ, lambda current, access, address, size, value, context:
            reads.append((address, size)), begin=framebuffer, end=framebuffer + 481 * 252 * 4 - 1)
        machine.hook_add(UC_HOOK_MEM_READ, lambda current, access, address, size, value, context:
            private_reads.append((address, size)), begin=TRACE_STATE, end=TRACE_STATE + 31)
        saved = {index: 0xabc000 + index * 16 for index in range(19, 30)}
        for index, value in saved.items():
            machine.reg_write(getattr(arm64_const, f'UC_ARM64_REG_X{index}'), value)
        for sequence in range(1, 16):
            machine.reg_write(arm64_const.UC_ARM64_REG_X0, message)
            machine.reg_write(UC_ARM64_REG_LR, stop)
            machine.emu_start(self.symbols['_boot_progress_stage'], stop, count=1000000)
            self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
            self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
            self.assertEqual(bytes(machine.mem_read(TRACE_STATE, 32)), b'\xa5' * 32)
            self.assertEqual(struct.unpack('<I', machine.mem_read(self.symbols['_stage_count'], 4))[0], sequence)
            entry = self.symbols['_stages'] + (sequence - 1) % 8 * 80
            self.assertEqual(bytes(machine.mem_read(entry, 80)).split(b'\0', 1)[0], b'probe')
            for index, value in saved.items():
                self.assertEqual(machine.reg_read(getattr(arm64_const, f'UC_ARM64_REG_X{index}')), value)
        self.assertEqual(reads, [])
        self.assertEqual(private_reads, [])

    def test_bootstrap_checkpoint_is_rate_limited(self):
        messages, counts = self.execute_user_trace('trace_user_bootstrap', repetitions=8)
        self.assertEqual(messages, ['thread-bootstrap checkpoint'] * 4)

    def test_native_stage_preserves_long_input_and_saved_registers(self):
        registers = [getattr(arm64_const, f'UC_ARM64_REG_X{index}') for index in range(31)]
        for content in (b'A' * 180, b'A' * 400):
            with self.subTest(length=len(content)):
                machine, framebuffer, stack, message, stop = self.native_console(480, 252, 481)
                machine.mem_write(message, content + b'\0')
                saved = {index: 0xabc000 + index * 16 for index in range(19, 30)}
                for index, value in saved.items():
                    machine.reg_write(registers[index], value)
                machine.reg_write(registers[0], message)
                machine.emu_start(self.symbols['_boot_progress_stage'], stop, count=5000000)
                self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
                self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
                self.assertEqual(bytes(machine.mem_read(message, len(content) + 1)), content + b'\0')
                self.assertEqual(bytes(machine.mem_read(self.symbols['_stages'], 80)), b'A' * 79 + b'\0')
                for index, value in saved.items():
                    self.assertEqual(machine.reg_read(registers[index]), value)

    def test_native_busy_stage_does_not_record_or_render(self):
        machine, framebuffer, stack, message, stop = self.native_console(480, 252, 481)
        machine.mem_write(self.symbols['_busy'], b'\x01')
        machine.reg_write(arm64_const.UC_ARM64_REG_X0, 0)
        machine.emu_start(self.symbols['_boot_progress_stage'], stop, count=1000000)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
        self.assertEqual(struct.unpack('<I', machine.mem_read(TRACE_STATE + 16, 4))[0], 0)
        self.assertEqual(struct.unpack('<I', machine.mem_read(self.symbols['_stage_count'], 4))[0], 0)

    def test_native_stage_runs_before_and_after_framebuffer_binding(self):
        machine, framebuffer, stack, message, stop = self.native_console(480, 252, 481)
        machine.mem_write(TRACE_STATE, b'\xa5' * 32)
        machine.mem_write(self.symbols['_framebuffer'], struct.pack('<Q', 0))
        for name in ('_width', '_height', '_stride'):
            machine.mem_write(self.symbols[name], struct.pack('<I', 0))
        for sequence, content, bound in ((1, b'early stage', False), (2, b'late stage', True)):
            if bound:
                machine.mem_write(self.symbols['_framebuffer'], struct.pack('<Q', framebuffer))
                for name, value in (('_width', 480), ('_height', 252), ('_stride', 481)):
                    machine.mem_write(self.symbols[name], struct.pack('<I', value))
            machine.mem_write(message, content + b'\0')
            machine.reg_write(arm64_const.UC_ARM64_REG_X0, message)
            machine.reg_write(UC_ARM64_REG_LR, stop)
            machine.emu_start(self.symbols['_boot_progress_stage'], stop, count=1000000)
            self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
            self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
            self.assertEqual(struct.unpack('<I', machine.mem_read(self.symbols['_stage_count'], 4))[0], sequence)
            entry = self.symbols['_stages'] + (sequence - 1) * 80
            self.assertEqual(bytes(machine.mem_read(entry, 80)).split(b'\0', 1)[0], content)
            self.assertEqual(bytes(machine.mem_read(TRACE_STATE, 32)), b'\xa5' * 32)

    def test_user_return_checkpoint_is_rate_limited_and_preserves_call_arguments(self):
        messages, counts = self.execute_user_trace('trace_user_return', repetitions=10)
        self.assertEqual(messages, ['EL0 recount begin PC=0x0000000123456789', 'EL0 recount done'] * 4)
        self.assertEqual(counts, (1, 4, 0, 0))

    def test_final_restore_checkpoint_preserves_all_registers_flags_and_saved_state(self):
        messages, counts = self.execute_user_trace('trace_user_restore', repetitions=8)
        self.assertEqual(messages, [
            'EL0 restore PC=0x0000000123456789',
            'EL0 restore CPSR=0x0000000000000000',
            'EL0 restore SP=0x0000000165432000',
            'EL0 restore SCTLR=0x0000000034d4593c',
        ] * 4)
        self.assertEqual(counts, (1, 0, 0, 0))

    def test_final_restore_logs_actual_nonzero_saved_cpsr(self):
        messages, counts = self.execute_user_trace('trace_user_restore', cpsr=0x60000000)
        self.assertIn('EL0 restore CPSR=0x0000000060000000', messages)

    def test_kernel_faults_after_return_checkpoint_have_a_separate_budget(self):
        messages, counts = self.execute_user_trace('trace_user_exception', repetitions=8,
            return_count=1, cpsr=5, esr=0x96000047)
        expected = ['EL1 sync ESR=0x0000000096000047',
            'EL1 sync PC=0x0000000123456789', 'EL1 sync FAR=0x00000001abcdef00']
        self.assertEqual(messages, expected + [
            'EL1 saved CPSR=0x0000000000000005', 'EL1 saved LR=0xfffffff0077a1234',
            'EL1 saved x0=0x0000000100edf000', 'EL1 saved x2=0x00000000000007f0',
        ] + expected * 3)
        self.assertEqual(counts, (1, 1, 0, 0))

    def test_kernel_fault_details_preserve_and_report_the_saved_pan_bit(self):
        messages, counts = self.execute_user_trace('trace_user_exception',
            return_count=1, cpsr=0x604003c4, esr=0x9600000f)
        self.assertIn('EL1 saved CPSR=0x00000000604003c4', messages)
        self.assertNotIn('EL0 SVC x16=0xffffffffffffffd9', messages)

    def test_kernel_fault_result_wrappers_preserve_arguments_returns_and_saved_registers(self):
        for label, function, message in (
            ('kernel_fast_fault', '_arm_fast_fault', 'EL1 fast_fault'),
            ('kernel_vm_fault', '_vm_fault$XNU_INTERNAL', 'EL1 vm_fault'),
        ):
            for result in (0, 1, 2, 0xfffffffe, 0xfffffff012345678):
                with self.subTest(label=label, result=result):
                    self.run_trace_wrapper(label, function, result,
                        [f'{message} ret=0x{result & 0xffffffff:08x}'])

    def test_kernel_fault_result_trace_requires_an_armed_observed_fault(self):
        for label, function in (
            ('kernel_fast_fault', '_arm_fast_fault'),
            ('kernel_vm_fault', '_vm_fault$XNU_INTERNAL'),
        ):
            for settings in ({'trace_ready': False}, {'kernel_count': 0}):
                with self.subTest(label=label, settings=settings):
                    self.run_trace_wrapper(label, function, 2, [], **settings)

    def test_kernel_fault_result_trace_stops_at_eight_events(self):
        for label, function, message in (
            ('kernel_fast_fault', '_arm_fast_fault', 'EL1 fast_fault'),
            ('kernel_vm_fault', '_vm_fault$XNU_INTERNAL', 'EL1 vm_fault'),
        ):
            with self.subTest(label=label):
                self.run_trace_wrapper(label, function, 0, [f'{message} ret=0x00000000'], result_count=7)
                self.run_trace_wrapper(label, function, 0, [], result_count=8)

    def test_user_svc_records_full_width_pc_and_signed_trap_number(self):
        messages, counts = self.execute_user_trace('trace_user_exception', repetitions=20)
        expected = ['EL0 sync ESR=0x0000000056000080', 'EL0 sync PC=0x0000000123456789',
                    'EL0 SVC x16=0xffffffffffffffd9']
        self.assertEqual(messages, expected * 12)
        self.assertEqual(counts, (1, 0, 0, 12))

    def test_user_abort_records_far_without_changing_saved_state(self):
        for esr in (0x82000007, 0x92000047):
            with self.subTest(esr=esr):
                messages, counts = self.execute_user_trace('trace_user_exception', esr=esr)
                self.assertEqual(messages, [f'EL0 sync ESR=0x{esr:016x}',
                    'EL0 sync PC=0x0000000123456789', 'EL0 sync FAR=0x00000001abcdef00'])
                self.assertEqual(counts, (1, 0, 1, 0))

    def test_user_faults_do_not_consume_the_separate_svc_trace_budget(self):
        messages, counts = self.execute_user_trace('trace_user_exception',
            esrs=[0x82000007] * 6 + [0x56000080] * 14)
        self.assertEqual(counts, (1, 0, 4, 12))
        self.assertEqual(len(messages), 48)
        self.assertEqual(messages.count('EL0 sync ESR=0x0000000082000007'), 4)
        self.assertEqual(messages.count('EL0 sync ESR=0x0000000056000080'), 12)

    def test_user_trace_skips_unarmed_unsupported_or_pre_return_kernel_states(self):
        for label, settings in (
            ('trace_user_return', {'ready': False}),
            ('trace_user_restore', {'ready': False}),
            ('trace_user_bootstrap', {'ready': False}),
            ('trace_user_exception', {'ready': False}),
            ('trace_user_exception', {'ready': False, 'return_count': 1, 'cpsr': 5}),
            ('trace_user_exception', {'cpsr': 5}),
            ('trace_user_exception', {'flavor': 20}),
        ):
            with self.subTest(label=label, settings=settings):
                messages, counts = self.execute_user_trace(label, **settings)
                self.assertEqual(messages, [])
                self.assertEqual(counts, (int(settings.get('ready', True)), settings.get('return_count', 0), 0, 0))

    def execute_user_trace(self, label, repetitions=1, ready=True, flavor=21, cpsr=0,
                           esr=0x56000080, esrs=None, return_count=0):
        registers = [getattr(arm64_const, f'UC_ARM64_REG_X{index}') for index in range(31)]
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        code, stack, state, stop = 0xfffffff007a6e9c0, 0x400000, 0x500000, 0x700000
        machine.mem_map(code & ~0xfff, 0x4000)
        machine.mem_write(code, self.hook)
        machine.mem_map(stack, 0x10000)
        machine.mem_map(state, 0x1000)
        machine.mem_map(stop, 0x1000)
        machine.mem_map(TRACE_STATE, 0x1000)
        machine.mem_write(TRACE_STATE, struct.pack('<4I', int(ready), return_count, 0, 0))
        machine.mem_write(state, struct.pack('<I', flavor))
        machine.mem_write(state + 8, struct.pack('<Q', 0x100edf000))
        machine.mem_write(state + 0x18, struct.pack('<Q', 0x7f0))
        machine.mem_write(state + 0xf8, struct.pack('<Q', 0xfffffff0077a1234))
        machine.mem_write(state + 0x100, struct.pack('<Q', 0x165432000))
        machine.mem_write(state + 0x108, struct.pack('<QI', 0x123456789, cpsr))
        machine.mem_write(state + 0x88, struct.pack('<Q', 0xffffffffffffffd9))
        saved_state = bytes(machine.mem_read(state, 0x200))
        target = 0xfffffff0073ff900 if label == 'trace_user_restore' else self.symbols[{
            'trace_user_return': '_recount_enter_user',
            'trace_user_exception': '_current_thread',
            'trace_user_bootstrap': '_dtrace_thread_bootstrap',
        }[label]]
        stage = self.symbols['_boot_progress_stage']
        for page in {target & ~0xfff, stage & ~0xfff}:
            machine.mem_map(page, 0x1000)
        machine.reg_write(arm64_const.UC_ARM64_REG_VBAR_EL1, 0xfffffff0073fe000)
        machine.reg_write(arm64_const.UC_ARM64_REG_CPACR_EL1, 0x300000)
        machine.cpr_write(3, 0, 1, 0, 0, 0x34d4593c)
        initial = {index: 0xabc000 + index * 16 for index in range(30)}
        initial.update({19: state, 21: state, 24: esr, 25: 0x1abcdef00})
        messages, calls, trace_events = [], [], []

        def dispatch(current, address, size, context):
            if address == stop:
                current.emu_stop()
                return
            if address not in (target, stage):
                return
            self.assertEqual(current.reg_read(UC_ARM64_REG_SP) % 16, 0)
            if address == stage:
                message = bytes(current.mem_read(current.reg_read(registers[0]), 160)).split(b'\0', 1)[0].decode()
                messages.append(message)
                trace_events.append(message)
            else:
                calls.append(address)
                trace_events.append('original')
                if label == 'trace_user_restore':
                    current.emu_stop()
                    return
                if label == 'trace_user_return':
                    self.assertEqual([current.reg_read(registers[index]) for index in range(8)],
                                     [initial[index] for index in range(8)])
            for index in range(1, 19):
                current.reg_write(registers[index], 0x76540000 + index)
            current.reg_write(registers[0], 0x5555)
            current.reg_write(arm64_const.UC_ARM64_REG_NZCV, 0x60000000)
            current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)
        events = esrs if esrs is not None else [esr] * repetitions
        for event_esr in events:
            initial[24] = event_esr
            for index, value in initial.items():
                machine.reg_write(registers[index], value)
            machine.reg_write(UC_ARM64_REG_SP, stack + 0xff00)
            machine.reg_write(UC_ARM64_REG_LR, stop)
            machine.reg_write(arm64_const.UC_ARM64_REG_NZCV, 0xa0000000)
            machine.emu_start(code + self.labels[label], stop + 4, count=10000)
            self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), target if label == 'trace_user_restore' else stop)
            self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
            if label == 'trace_user_restore':
                for index in range(19):
                    self.assertEqual(machine.reg_read(registers[index]), initial[index])
                self.assertEqual(machine.reg_read(UC_ARM64_REG_LR), stop)
                self.assertEqual(machine.reg_read(arm64_const.UC_ARM64_REG_NZCV), 0xa0000000)
            else:
                self.assertEqual(machine.reg_read(registers[0]), 0x5555)
            for index in range(19, 30):
                self.assertEqual(machine.reg_read(registers[index]), initial[index])
            self.assertEqual(bytes(machine.mem_read(state, 0x200)), saved_state)
        self.assertEqual(calls, [target] * len(events))
        if label == 'trace_user_return':
            traced = min(len(events), max(0, 4 - return_count)) if ready else 0
            self.assertEqual(trace_events, [
                'EL0 recount begin PC=0x0000000123456789', 'original', 'EL0 recount done',
            ] * traced + ['original'] * (len(events) - traced))
        restore_count, kernel_count = struct.unpack('<2I', machine.mem_read(TRACE_STATE + 24, 8))
        self.assertEqual(restore_count, min(4, len(events)) if ready and label == 'trace_user_restore' else 0)
        kernel_traced = ready and label == 'trace_user_exception' and flavor == 21 and cpsr & 15 and return_count
        self.assertEqual(kernel_count, min(4, len(events)) if kernel_traced else 0)
        return messages, struct.unpack('<4I', machine.mem_read(TRACE_STATE, 16))

    def test_exec_stage_wrappers_preserve_arguments_result_and_saved_registers(self):
        pairs = (
            ('cloneproc', '_cloneproc', True), ('activate', '_exec_activate_image', False),
            ('switch_task', '_proc_exec_switch_task', True), ('signature', '_process_signature', False),
            ('load_machfile', '_load_machfile', False), ('copyout_strings', '_exec_copyout_strings', False),
        )
        for label, function, pointer_result in pairs:
            results = (0, 0xfffffff012345678) if pointer_result else (0, 2, 14, 0xfffffffe)
            for result in results:
                with self.subTest(label=label, result=result):
                    expected = (f'exec-stage {label} returned {"non-NULL" if result else "NULL"}'
                                if pointer_result else f'exec-stage {label} ret=0x{result:08x}')
                    detail = (['switch new_task active ret=0x00000001',
                               'switch current_thread active ret=0x00000001',
                               'switch old_p_lflag ret=0x00000000'] if label == 'switch_task' else [])
                    self.run_trace_wrapper(f'exec_{label}', function, result,
                                           [f'exec-stage {label} begin', *detail, expected])

    def test_trace_wrappers_preserve_arguments_result_and_saved_registers(self):
        pairs = (
            ('coveredvp', '_prepare_coveredvp'), ('filesystem', '_VFS_MOUNT'),
            ('device_open', '_VNOP_OPEN'), ('setmounting', '_vfs_setmounting'),
        )
        for label, function in pairs:
            for error in (0, 1, 16):
                with self.subTest(label=label, error=error):
                    self.run_trace_wrapper(label, function, error,
                                           [f'mount-stage {label} err=0x{error:02x}'] if error else [])

    def test_switch_task_inactive_observations_do_not_change_return(self):
        self.run_trace_wrapper('exec_switch_task', '_proc_exec_switch_task', 0x12345678, [
            'exec-stage switch_task begin', 'switch new_task active ret=0x00000000',
            'switch current_thread active ret=0x00000000', 'switch old_p_lflag ret=0x00000008',
            'exec-stage switch_task returned non-NULL'], activity=(0, 0, 8))

    def run_trace_wrapper(self, label, function, returned, expected_messages, activity=(1, 1, 0),
                          trace_ready=True, kernel_count=1, result_count=0):
        registers = [getattr(arm64_const, f'UC_ARM64_REG_X{index}') for index in range(31)]
        machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        code, stack, stop = 0x100000, 0x400000, 0x700000
        machine.mem_map(code, 0x4000)
        machine.mem_write(code, self.hook)
        machine.mem_map(stack, 0x10000)
        machine.mem_map(stop, 0x1000)
        if label.startswith('kernel_'):
            machine.mem_map(TRACE_STATE, 0x1000)
            machine.mem_write(TRACE_STATE,
                struct.pack('<8I', int(trace_ready), 0, 0, 0, result_count, 0, 0, kernel_count))
        target = self.symbols[function]
        stage = self.symbols['_boot_progress_stage']
        helpers = {self.symbols[name]: name for name in ('_task_is_active', '_current_thread', '_thread_is_active')}
        for page in {address & ~0xfff for address in (target, stage, *helpers)}:
            machine.mem_map(page, 0x1000)
        initial = {index: 0xabc000 + index * 16 for index in range(30)}
        if label == 'exec_switch_task':
            machine.mem_map(0x600000, 0x2000)
            initial[0], initial[3] = 0x600000, 0x601000
            machine.mem_write(initial[0] + 0x458, struct.pack('<I', activity[2]))
        for index, value in initial.items():
            machine.reg_write(registers[index], value)
        machine.reg_write(UC_ARM64_REG_SP, stack + 0xff00)
        machine.reg_write(UC_ARM64_REG_LR, stop)
        calls, messages = [], []

        def dispatch(current, address, size, context):
            if address == stop:
                current.emu_stop()
                return
            if address not in (target, stage, *helpers):
                return
            self.assertEqual(current.reg_read(UC_ARM64_REG_SP) % 16, 0)
            if address in helpers:
                name = helpers[address]
                if name == '_task_is_active':
                    self.assertEqual(current.reg_read(registers[0]), initial[3])
                elif name == '_thread_is_active':
                    self.assertEqual(current.reg_read(registers[0]), 0x12345678)
                result = {'_current_thread': 0x12345678,
                          '_task_is_active': activity[0], '_thread_is_active': activity[1]}[name]
            elif address == target:
                self.assertEqual([current.reg_read(registers[index]) for index in range(8)],
                                 [initial[index] for index in range(8)])
                calls.append(address)
                result = returned
            else:
                message = bytes(current.mem_read(current.reg_read(registers[0]), 80)).split(b'\0', 1)[0].decode()
                messages.append(message)
                result = 0
            for index in range(1, 19):
                current.reg_write(registers[index], 0x76540000 + index)
            current.reg_write(registers[0], result)
            current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

        machine.hook_add(UC_HOOK_CODE, dispatch)
        machine.emu_start(code + self.labels[f'trace_{label}'], stop + 4, count=10000)
        self.assertEqual(calls, [target])
        self.assertEqual(machine.reg_read(registers[0]), returned)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_PC), stop)
        self.assertEqual(machine.reg_read(UC_ARM64_REG_SP), stack + 0xff00)
        for index in range(19, 30):
            self.assertEqual(machine.reg_read(registers[index]), initial[index])
        self.assertEqual(messages, expected_messages)
        if label.startswith('kernel_'):
            traced = int(trace_ready and kernel_count > 0 and result_count < 8)
            self.assertEqual(struct.unpack('<8I', machine.mem_read(TRACE_STATE, 32)),
                (int(trace_ready), 0, 0, 0, result_count + traced, 0, 0, kernel_count))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', type=Path, default=DEVICE / 'out/fairlady/kernel/kernel.prelinked.macho')
    parser.add_argument('--object', type=Path, default=Path('/tmp/mount_hook.o'))
    parser.add_argument('--baseline', type=Path)
    ARGUMENTS, remaining = parser.parse_known_args()
    unittest.main(argv=[__file__, *remaining])
