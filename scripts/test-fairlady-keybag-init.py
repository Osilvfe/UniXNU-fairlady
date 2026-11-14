#!/usr/bin/env python3
"""Execute unchanged 20H392 keybagd branches with synthetic external services."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from unicorn import Uc, UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0


KEYBAG_SHA256 = '747271703b7aff98420ed23788a362716025506d8d0ba8c703fb78e5b3ec1b9b'
BASE = 0x100000000
MEMORY = 0x2000000
STOP = MEMORY + 0x1f000


def exercise(data, bootargs=b'', connection=0, start=0x12bec):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(BASE, 0x80000)
    machine.mem_map(MEMORY, 0x20000)
    position = 32
    for command_index in range(struct.unpack_from('<I', data, 16)[0]):
        command, size = struct.unpack_from('<II', data, position)
        if command == 0x19:
            address, memory_size, offset, file_size = struct.unpack_from('<4Q', data, position + 24)
            if file_size:
                assert BASE <= address and address + memory_size <= BASE + 0x80000
                machine.mem_write(address, data[offset:offset + file_size])
        position += size
    machine.mem_write(BASE + 0x2c340, struct.pack('<Q', MEMORY))
    calls = []
    outcome = {}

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
        arguments = [current.reg_read(UC_ARM64_REG_X0 + index) for index in range(8)]
        relative = address - BASE
        if relative == 0x12bfc:
            outcome['checkpoint'] = 'after load_devicebag'
            current.emu_stop()
            return
        if relative == 0x12228:
            outcome['fatality'] = string(arguments[0])
            current.emu_stop()
            return
        if relative == 0x2065c:
            outcome['reboot_options'] = arguments[0]
            current.emu_stop()
            return
        if relative == 0x207e8:
            assert string(arguments[0]) == 'kern.bootargs'
            current.mem_write(arguments[1], bootargs + b'\0')
            current.mem_write(arguments[2], struct.pack('<Q', len(bootargs) + 1))
            result = 0
        elif relative == 0x200e0:
            current.mem_write(arguments[0], bytes(arguments[1]))
            result = 0
        elif relative == 0x207b8:
            needle = string(arguments[1]).encode()
            content = bytes(current.mem_read(arguments[0], arguments[2]))
            offset = content.find(needle)
            result = arguments[0] + offset if offset >= 0 else 0
        elif relative == 0x1a97c:
            calls.append('synthetic AppleKeyStore connection')
            result = connection
        elif relative == 0x11d98:
            calls.append('original logging call')
            result = 0
        elif relative == 0x1dfc:
            calls.append('synthetic missing on-disk keybag')
            result = 0
        elif relative == 0x1ff48:
            assert connection and arguments[1] == 14
            calls.append('synthetic selector 14: no system bag')
            result = 0xe00002f0
        else:
            assert not 0x1fc0c <= relative < 0x20920, hex(relative)
            return
        current.reg_write(UC_ARM64_REG_X0, result)
        current.reg_write(UC_ARM64_REG_PC, current.reg_read(UC_ARM64_REG_LR))

    machine.hook_add(UC_HOOK_CODE, hook)
    machine.reg_write(UC_ARM64_REG_SP, MEMORY + 0x10000)
    machine.reg_write(UC_ARM64_REG_LR, STOP)
    machine.emu_start(BASE + start, STOP, count=100000)
    assert outcome, 'instruction budget exhausted without a checkpoint'
    outcome['calls'] = calls
    return outcome


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('keybagd', type=Path)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    data = args.keybagd.read_bytes()
    assert hashlib.sha256(data).hexdigest() == KEYBAG_SHA256
    missing_service = exercise(data)
    assert missing_service['fatality'] == 'failed to load system bag'
    assert missing_service['calls'] == ['synthetic AppleKeyStore connection'] * 2
    missing_file = exercise(data, connection=77)
    assert missing_file['fatality'] == 'kb_load'
    shared = exercise(data, b'-v -apfs_shared_datavolume')
    assert shared['checkpoint'] == 'after load_devicebag' and not shared['calls']
    wrong_argument = exercise(data, b'-v apfs_shared_datavolume=1')
    assert wrong_argument['fatality'] == missing_service['fatality']
    reboot = exercise(data, start=0x1231c)
    assert reboot['reboot_options'] == 0
    report = dict(keybagd_sha256=KEYBAG_SHA256, missing_service=missing_service, missing_file=missing_file,
                  shared_data_argument=shared, fatality_reboot=reboot, external_services_synthetic=True,
                  hardware_keybag_error_captured=False, keybag_or_data_provisioned=False,
                  ipados17_allowlist_path_not_assumed=True)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
