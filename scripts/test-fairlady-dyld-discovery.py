#!/usr/bin/env python3
"""Exercise the supplied dyld's Security/CacheFinder code with synthetic policy and I/O."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0


DYLD_SHA256 = '5806834564fe6462ae981d0915d612b1eb2f6f168822b5d278bee56254933757'
SECURITY = 0x1760c
CACHE_FINDER = 0x17ad4
PROCESS = 0x2001000
ENVIRONMENT = 0x2002000
STOP = 0x2ff0000
CACHE_DIRECTORY = '/private/preboot/System/Library/Caches/com.apple.dyld'
DEFAULT_DIRECTORY = '/System/Library/Caches/com.apple.dyld/'


def exercise(data, policy_flags, inject_environment, platform=2, descriptor=7):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(0, 0x1000000)
    machine.mem_map(0x2000000, 0x1000000)
    position = 32
    for _ in range(struct.unpack_from('<I', data, 16)[0]):
        command, size = struct.unpack_from('<II', data, position)
        if command == 0x19:
            address, memory_size, offset, file_size = struct.unpack_from('<4Q', data, position + 24)
            assert address + memory_size <= 0x1000000
            machine.mem_write(address, data[offset:offset + file_size])
        position += size

    def write64(address, value):
        machine.mem_write(address, struct.pack('<Q', value))

    def read64(address):
        return struct.unpack('<Q', machine.mem_read(address, 8))[0]

    def string(address):
        value = bytearray()
        for index in range(4096):
            character = machine.mem_read(address + index, 1)[0]
            if not character:
                return bytes(value)
            value.append(character)
        raise AssertionError('Unterminated string')

    entries = [b'KEEP=present']
    if inject_environment:
        entries.insert(0, ('DYLD_SHARED_CACHE_DIR=' + CACHE_DIRECTORY).encode())
    for index, entry in enumerate(entries):
        address = 0x2005000 + index * 512
        machine.mem_write(address, entry + b'\0')
        write64(ENVIRONMENT + index * 8, address)
    apple_vector = ENVIRONMENT + (len(entries) + 1) * 8
    write64(apple_vector, 0x2006000)
    machine.mem_write(0x2006000, b'executable_path=/sbin/launchd\0')
    write64(PROCESS + 0x68, ENVIRONMENT)
    write64(PROCESS + 0x70, apple_vector)
    write64(PROCESS + 0x80, 8)
    machine.mem_write(PROCESS + 0x3c, struct.pack('<I', platform))
    machine.mem_write(PROCESS + 0x90, struct.pack('<I', 1))
    opened = []
    pruned = []

    def hook(current, address, size, context):
        del size, context
        arguments = [current.reg_read(UC_ARM64_REG_X0 + index) for index in range(3)]
        if address == 0x177d0:
            pruned.append(True)
            return
        if address == 0x2f408:
            result = 0
        elif address == 0x1772c:
            result = policy_flags
        elif address == 0x10c0:
            result = len(string(arguments[0]))
        elif address == 0x1ef0:
            left = string(arguments[0])[:arguments[2]]
            right = string(arguments[1])[:arguments[2]]
            result = (left > right) - (left < right)
        elif address == 0x5460:
            current.mem_write(arguments[0], bytes(arguments[1]))
            result = 0
        elif address == 0x2fca0:
            opened.append(string(arguments[1]).decode())
            result = descriptor
        elif address == 0x5fbd0:
            raise AssertionError('No-ignition flag did not select the expected branch')
        else:
            return
        current.reg_write(UC_ARM64_REG_X0, result & ((1 << 64) - 1))
        current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

    machine.hook_add(UC_HOOK_CODE, hook)

    def invoke(address, arguments):
        machine.reg_write(UC_ARM64_REG_SP, 0x2fe0000)
        machine.reg_write(UC_ARM64_REG_LR, STOP)
        for index, value in enumerate(arguments):
            machine.reg_write(UC_ARM64_REG_X0 + index, value)
        machine.emu_start(address, STOP, count=100000)
        assert machine.reg_read(UC_ARM64_REG_PC) == STOP

    invoke(SECURITY, [0x2000000, PROCESS, 0x2007000])
    assert string(read64(ENVIRONMENT)) == (entries[0] if not pruned else b'KEEP=present')
    assert string(read64(read64(PROCESS + 0x70))) == b'executable_path=/sbin/launchd'
    invoke(CACHE_FINDER, [0x2004000, PROCESS, 0x2003000, 0x2007000])
    expected = CACHE_DIRECTORY if inject_environment and not pruned else DEFAULT_DIRECTORY
    assert opened == [expected]
    assert struct.unpack('<i', machine.mem_read(0x2004000, 4))[0] == descriptor
    return dict(platform=platform, policy_flags=policy_flags, injected_environment=inject_environment,
                environment_pruned=bool(pruned), opened=opened, directory_fd=descriptor)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dyld', type=Path)
    parser.add_argument('--report', type=Path)
    arguments = parser.parse_args()
    data = arguments.dyld.read_bytes()
    assert hashlib.sha256(data).hexdigest() == DYLD_SHA256, 'Offsets require the exact supplied OS dyld'
    cases = [exercise(data, flags, inject, platform) for platform, flags, inject in
             ((2, 0, True), (2, 0x12, True), (2, 0, False), (1, 0, True), (1, 0x12, True))]
    assert not cases[0]['environment_pruned'] and cases[3]['environment_pruned']
    assert not cases[4]['environment_pruned']
    cases.append(exercise(data, 0, True, descriptor=0))
    report = dict(dyld_sha256=DYLD_SHA256, cases=cases, hardware_observed=False,
                  scope='Original Security and CacheFinder instructions; synthetic AMFI flags, internalInstall, libc and open')
    if arguments.report:
        arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
