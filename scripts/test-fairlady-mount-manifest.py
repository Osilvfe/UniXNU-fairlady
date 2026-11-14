#!/usr/bin/env python3
"""Execute the original iOS 16 mount manifest reader with synthetic CF/IOKit calls."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0


MOUNT_SHA256 = 'ac55c4c7d200d0153cc266b39d69d4d771a9707ac91eefec94f83eb2522364df'
BASE = 0x100000000
READER = BASE + 0x4a2c
PHASE = BASE + 0x5f94
STOP = 0x301f000
OUTPUT = 0x2001000


def exercise(data, digest, capacity=256, chosen=True, phase=False):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(BASE, 0x20000)
    machine.mem_map(0x2000000, 0x20000)
    machine.mem_map(0x3000000, 0x20000)
    position = 32
    for command_index in range(struct.unpack_from('<I', data, 16)[0]):
        command, size = struct.unpack_from('<II', data, position)
        if command == 0x19:
            address, memory_size, offset, file_size = struct.unpack_from('<4Q', data, position + 24)
            if file_size:
                assert BASE <= address and address + memory_size <= BASE + 0x20000
                machine.mem_write(address, data[offset:offset + file_size])
        position += size
    machine.mem_write(BASE + 0x80f0, struct.pack('<Q', 0x2000000))
    machine.mem_write(BASE + 0x80f8, struct.pack('<Q', 0x2000010))
    machine.mem_write(BASE + 0x8230, struct.pack('<Q', 0x2000020))
    machine.mem_write(BASE + 0x8200, struct.pack('<Q', 0x2000030))
    machine.mem_write(OUTPUT, b'untouched\0')
    messages = []
    reads = []

    def string(address):
        result = bytearray()
        for index in range(512):
            value = machine.mem_read(address + index, 1)[0]
            if not value:
                return result.decode()
            result.append(value)
        raise AssertionError('unbounded string')

    def hook(current, address, size, context):
        del size, context
        arguments = [current.reg_read(UC_ARM64_REG_X0 + index) for index in range(4)]
        if phase and address == BASE + 0x5fd4:
            current.emu_stop()
            return
        if address == BASE + 0x69d4:
            assert string(arguments[1]) == 'IODeviceTree:/chosen'
            result = 77 if chosen else 0
        elif address == BASE + 0x69c8:
            key_pointer = struct.unpack('<Q', current.mem_read(arguments[1] + 16, 8))[0]
            if key_pointer < BASE:
                key_pointer += BASE
            assert string(key_pointer) == 'boot-manifest-hash'
            reads.append('boot-manifest-hash')
            result = 88 if digest is not None else 0
        elif address == BASE + 0x6968:
            assert arguments[0] == 88 and digest is not None
            result = len(digest)
        elif address == BASE + 0x695c:
            assert arguments[:3] == [88, 0, len(digest)]
            current.mem_write(arguments[3], digest)
            result = 0
        elif address in (BASE + 0x6998, BASE + 0x69bc):
            result = 0
        elif address == BASE + 0x6b78:
            messages.append(bytes(current.mem_read(arguments[0], arguments[1] * arguments[2])).decode())
            result = arguments[2]
        elif phase and address == BASE + 0x6d7c:
            assert arguments[0] == 2
            messages.append('synthetic sysexit_np(ENOENT)=EX_NOINPUT')
            result = 66
        elif phase and address == BASE + 0x6cec:
            assert arguments[0] == 2
            current.mem_write(0x2002000, b'No such file or directory\0')
            result = 0x2002000
        elif phase and address == BASE + 0x6af4:
            assert arguments[0] == 66 and string(arguments[1]) == 'failed to get boot manifest hash - %s'
            current.emu_stop()
            return
        else:
            return
        current.reg_write(UC_ARM64_REG_X0, result)
        current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

    machine.hook_add(UC_HOOK_CODE, hook)
    machine.reg_write(UC_ARM64_REG_SP, 0x300f000)
    machine.reg_write(UC_ARM64_REG_LR, STOP)
    machine.reg_write(UC_ARM64_REG_X0, 1 if phase else OUTPUT)
    machine.reg_write(UC_ARM64_REG_X0 + 1, 0 if phase else capacity)
    machine.emu_start(PHASE if phase else READER, STOP, count=100000)
    return dict(pc=machine.reg_read(UC_ARM64_REG_PC), result=machine.reg_read(UC_ARM64_REG_X0),
                output=string(OUTPUT), reads=reads, messages=messages)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mount', type=Path)
    parser.add_argument('--digest', required=True)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    data = args.mount.read_bytes()
    assert hashlib.sha256(data).hexdigest() == MOUNT_SHA256
    digest = bytes.fromhex(args.digest)
    assert len(digest) == 48
    missing = exercise(data, None)
    assert missing['pc'] == STOP and missing['result'] == 2 and missing['output'] == 'untouched'
    assert missing['reads'] == ['boot-manifest-hash'] and missing['messages'] == ['failed to get boot-manifest-hash\n']
    absent = exercise(data, digest, chosen=False)
    assert absent['result'] == 2 and absent['messages'] == ['failed to get chosen info\n']
    positive = exercise(data, digest)
    assert positive['pc'] == STOP and positive['result'] == 0 and positive['output'] == digest.hex().upper()
    small = exercise(data, digest, capacity=96)
    assert small['result'] == 22 and small['output'] == 'untouched'
    failed_phase = exercise(data, None, phase=True)
    assert failed_phase['pc'] == BASE + 0x6af4 and failed_phase['result'] == 66
    good_phase = exercise(data, digest, phase=True)
    assert good_phase['pc'] == BASE + 0x5fd4
    report = dict(mount_sha256=MOUNT_SHA256, missing_property_errno=2, valid_hash_read=True,
                  bad_capacity_errno=22, phase_missing_hash_reaches_errx=True,
                  sysexit_np_mapping_synthetic=True, cf_iokit_synthetic=True, hardware_stderr_captured=False)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
