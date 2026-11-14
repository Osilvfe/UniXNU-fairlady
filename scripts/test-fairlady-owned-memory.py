#!/usr/bin/env python3
"""Exercise the pinned firmware loader's actual ARM64 ADT parser, not RAM allocation."""
import argparse
import hashlib
import json
from pathlib import Path
import runpy
import struct

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0


LOADER_SHA256 = '74d7ff2781bdfd051adeed13512315233619e9ba0d0ac1d898497ac5124535ed'
PARSER = 0x276c


def parse_with_firmware(loader, tree):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(0, 0x10000)
    machine.mem_map(0x2000000, 0x20000)
    machine.mem_map(0x3000000, 0x10000)
    pe_offset = struct.unpack_from('<I', loader, 0x3c)[0]
    assert loader[pe_offset:pe_offset + 4] == b'PE\0\0'
    count = struct.unpack_from('<H', loader, pe_offset + 6)[0]
    optional_size = struct.unpack_from('<H', loader, pe_offset + 20)[0]
    section_start = pe_offset + 24 + optional_size
    for index in range(count):
        virtual_size, address, size, offset = struct.unpack_from('<4I', loader, section_start + index * 40 + 8)
        assert address + max(size, virtual_size) < 0x10000
        machine.mem_write(address, loader[offset:offset + size])
    machine.mem_write(0x2000000, tree)
    state = 0x2010000
    machine.mem_write(state, struct.pack('<5Q', 0, (1 << 64) - 1, (1 << 64) - 1, (1 << 64) - 1, 0))
    stack = 0x300f000
    stop = 0x300ff00
    machine.mem_write(stack, struct.pack('<2Q', state + 32, state + 40))
    arguments = [0x2000000, len(tree), state, 0, 3, state + 8, state + 16, state + 24]
    for index, value in enumerate(arguments):
        machine.reg_write(UC_ARM64_REG_X0 + index, value)
    machine.reg_write(UC_ARM64_REG_SP, stack)
    machine.reg_write(UC_ARM64_REG_LR, stop)
    machine.emu_start(PARSER, stop, count=1000000)
    assert machine.reg_read(UC_ARM64_REG_PC) == stop
    consumed, ramdisk, trust, _, window = struct.unpack('<5Q', machine.mem_read(state, 40))
    return dict(accepted=bool(machine.reg_read(UC_ARM64_REG_X0)), consumed=consumed,
                trust_offset=trust, ramdisk_offset=ramdisk, requested_window=window,
                keep_packed=bool(machine.mem_read(state + 40, 1)[0]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('loader', type=Path)
    parser.add_argument('adt', type=Path)
    parser.add_argument('--report', type=Path)
    parser.add_argument('--ram-data', action='store_true')
    arguments = parser.parse_args()
    loader = arguments.loader.read_bytes()
    assert hashlib.sha256(loader).hexdigest() == LOADER_SHA256, 'Function offset requires the exact firmware component'
    generator = runpy.run_path(str(Path(__file__).with_name('make-fairlady-adt.py')))
    original = arguments.adt.read_bytes()
    if arguments.ram_data:
        chosen = generator['chosen_properties'](original)
        seed = chosen['random-seed']
        previous, = struct.unpack('<Q', chosen['darwinboot-memory-size'])
        expected = generator['make_tree'](previous, seed, ramdisk=True, trust_cache=True,
                                         root_match_uuid='DADD93F8-DBBF-4B17-A1DF-0F11E64172F7',
                                         iphone_identity=True, ephemeral_data=True)
        assert original == expected
        updated = original
    else:
        updated, previous = generator['resize_owned_memory'](original, 0x20000000, 'DADD93F8-DBBF-4B17-A1DF-0F11E64172F7')
    results = []
    for tree, expected in ((original, previous), (updated, 0x20000000)):
        result = parse_with_firmware(loader, tree)
        assert result['accepted'] and result['consumed'] == len(tree) and result['requested_window'] == expected
        assert result['trust_offset'] < len(tree)
        if arguments.ram_data:
            assert result['ramdisk_offset'] < len(tree)
            assert tree[result['ramdisk_offset']:result['ramdisk_offset'] + 16] == bytes(16)
        results.append(result)
    seed = generator['chosen_properties'](original)['random-seed']
    for invalid in (0x08000000, 0x20000001, 0x200200000):
        tree = generator['make_tree'](invalid, seed, trust_cache=True)
        assert not parse_with_firmware(loader, tree)['accepted']
    report = dict(loader_sha256=LOADER_SHA256, valid_trees=results, invalid_windows_refused=3,
                  actual_uefi_allocation_observed=False, hardware_tested=False)
    if arguments.report:
        arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
