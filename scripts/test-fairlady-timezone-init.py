#!/usr/bin/env python3
"""Execute original tzinit link/exit branches with host FS and synthetic libc++."""
import argparse
import errno
import hashlib
import json
import os
from pathlib import Path
import struct
import tempfile

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0


TZINIT_SHA256 = '1e13c6f7c32b810a043a5e28dccc1d24ddf83b69ddc3323d500d3aefa91ff9ef'
BASE = 0x100000000
MEMORY = 0x2000000
STOP = MEMORY + 0x1f000
ERRNO = MEMORY + 0x3000
EXCEPTION = MEMORY + 0x3100
TARGET = '/usr/share/zoneinfo.default'
LINK = '/var/db/timezone/zoneinfo'


def exercise(data, sandbox, final_errno=None):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(BASE, 0x40000)
    machine.mem_map(MEMORY, 0x20000)
    position = 32
    for command_index in range(struct.unpack_from('<I', data, 16)[0]):
        command, size = struct.unpack_from('<II', data, position)
        if command == 0x19:
            address, memory_size, offset, file_size = struct.unpack_from('<4Q', data, position + 24)
            if file_size:
                assert BASE <= address and address + memory_size <= BASE + 0x40000
                machine.mem_write(address, data[offset:offset + file_size])
        position += size
    machine.mem_write(MEMORY + 0x2000, TARGET.encode() + b'\0')
    machine.mem_write(MEMORY + 0x1020, struct.pack('<3Q', MEMORY + 0x2000, len(TARGET), 1 << 63))
    machine.mem_write(ERRNO, struct.pack('<i', final_errno or 0))
    calls = []
    outcome = {}
    allocation = MEMORY + 0x4000

    def string(address):
        result = bytearray()
        for index in range(512):
            value = machine.mem_read(address + index, 1)[0]
            if not value:
                return result.decode()
            result.append(value)
        raise AssertionError('unbounded string')

    def hook(current, address, size, context):
        nonlocal allocation
        del size, context
        arguments = [current.reg_read(UC_ARM64_REG_X0 + index) for index in range(4)]
        relative = address - BASE
        if relative == 0x739c:
            content = string(arguments[1]).encode()
            current.mem_write(allocation, content + b'\0')
            current.mem_write(arguments[0], struct.pack('<3Q', allocation, len(content), 1 << 63))
            allocation += 0x400
            result = arguments[0]
        elif relative in (0x12218, 0x1220c):
            destination = string(arguments[0] if relative == 0x12218 else arguments[1])
            assert destination == LINK
            path = sandbox / destination.lstrip('/')
            operation = 'unlink' if relative == 0x12218 else 'symlink'
            try:
                if operation == 'unlink':
                    os.unlink(path)
                else:
                    assert string(arguments[0]) == TARGET
                    os.symlink(TARGET, path)
                result = 0
                calls.append(dict(operation=operation, path=destination, errno=0))
            except OSError as failure:
                current.mem_write(ERRNO, struct.pack('<i', failure.errno))
                result = 0xffffffff
                calls.append(dict(operation=operation, path=destination, errno=failure.errno))
        elif relative == 0x1211c:
            result = ERRNO
        elif relative == 0x12224:
            calls.append(dict(warning_format=string(arguments[0])))
            result = 0
        elif relative == 0x120bc:
            assert arguments[0] == 4
            result = EXCEPTION
        elif relative == 0x12104:
            outcome['exception_errno'] = struct.unpack('<i', current.mem_read(arguments[0], 4))[0]
            current.emu_stop()
            return
        elif relative in (0x120a4, 0x120c8):
            result = arguments[0]
        elif relative == 0x12158:
            outcome['exit_status'] = arguments[0]
            current.emu_stop()
            return
        elif relative == 0x120f8:
            outcome['rethrows'] = True
            current.emu_stop()
            return
        else:
            assert not 0x12000 <= relative < 0x12300, hex(relative)
            return
        current.reg_write(UC_ARM64_REG_X0, result)
        current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

    machine.hook_add(UC_HOOK_CODE, hook)
    machine.reg_write(UC_ARM64_REG_SP, MEMORY + 0x10000)
    machine.reg_write(UC_ARM64_REG_LR, STOP)
    machine.reg_write(UC_ARM64_REG_X0, MEMORY + 0x1000)
    machine.emu_start(BASE + (0x4f04 if final_errno is None else 0x717c), STOP, count=100000)
    if machine.reg_read(UC_ARM64_REG_PC) == STOP:
        outcome['returned'] = True
    assert outcome, 'instruction budget exhausted without a checkpoint'
    outcome['calls'] = calls
    return outcome


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tzinit', type=Path)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    data = args.tzinit.read_bytes()
    assert hashlib.sha256(data).hexdigest() == TZINIT_SHA256
    with tempfile.TemporaryDirectory(prefix='fairlady-tzinit-') as directory:
        sandbox = Path(directory)
        parent = sandbox / 'var/db/timezone'
        parent.parent.mkdir(parents=True)
        missing = exercise(data, sandbox)
        assert missing['exception_errno'] == errno.ENOENT
        assert [call['errno'] for call in missing['calls'] if 'errno' in call] == [errno.ENOENT] * 2
        parent.mkdir(mode=0o755)
        present = exercise(data, sandbox)
        assert present['returned'] and os.readlink(parent / 'zoneinfo') == TARGET
        repeated = exercise(data, sandbox)
        assert repeated['returned'] and os.readlink(parent / 'zoneinfo') == TARGET
        (parent / 'zoneinfo').unlink()
        parent.rmdir()
        parent.write_text('not a directory')
        wrong_type = exercise(data, sandbox)
        assert wrong_type['exception_errno'] == errno.ENOTDIR
        final_exits = {str(value): exercise(data, sandbox, final_errno=value) for value in (2, 30)}
        assert all(final_exits[str(value)]['exit_status'] == value for value in (2, 30))
        invalid_errno = exercise(data, sandbox, final_errno=0)
        assert invalid_errno['rethrows'] and 'exit_status' not in invalid_errno
    report = dict(tzinit_sha256=TZINIT_SHA256, missing_parent=missing, original_parent=present,
                  repeated_install=repeated, non_directory_parent=wrong_type, final_catch_exits=final_exits,
                  invalid_errno=invalid_errno, libcxx_and_exception_runtime_synthetic=True,
                  exception_unwinding_executed=False, filesystem_backend='temporary host filesystem',
                  native_apple_apfs_tested=False, hardware_tzinit_success_observed=False)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
