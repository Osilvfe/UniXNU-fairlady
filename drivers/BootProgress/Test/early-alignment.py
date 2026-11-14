#!/usr/bin/env python3
"""Execute linked ARM64 entry code at a physical address with aligned accesses enforced."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from unicorn import Uc, UcError, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE
from unicorn import arm64_const


def macho(data):
    assert struct.unpack_from('<II', data) == (0xfeedfacf, 0x100000c)
    offset = 32
    segments = []
    symbols = {}
    for _ in range(struct.unpack_from('<I', data, 16)[0]):
        command, size = struct.unpack_from('<II', data, offset)
        if command == 0x19:
            segments.append(struct.unpack_from('<4Q', data, offset + 24))
        elif command == 2:
            symbol_offset, count, string_offset, string_size = struct.unpack_from('<4I', data, offset + 8)
            for index in range(count):
                name, kind, section, description, value = struct.unpack_from(
                    '<IBBHQ', data, symbol_offset + 16 * index)
                if not name or not kind & 0xe:
                    continue
                start = string_offset + name
                end = data.index(b'\0', start, string_offset + string_size)
                symbols[data[start:end].decode()] = value
        offset += size
    return segments, symbols


def execute(path):
    data = path.read_bytes()
    segments, symbols = macho(data)
    virtual_base = min(address for address, size, _, _ in segments if size)
    physical_base = 0x90000000

    def physical(address):
        return physical_base + address - virtual_base

    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    for address, size, file_offset, file_size in segments:
        if size:
            machine.mem_map(physical(address), (size + 4095) & ~4095)
            machine.mem_write(physical(address), data[file_offset:file_offset + file_size])
    boot_args, framebuffer = 0x80000000, 0x81000000
    width, height = 360, 1260
    framebuffer_bytes = width * height * 4
    machine.mem_map(boot_args, 4096)
    machine.mem_map(framebuffer, (framebuffer_bytes + 4095) & ~4095)
    arguments = bytearray(4096)
    struct.pack_into('<3Q', arguments, 8, virtual_base, physical_base, 0x20000000)
    struct.pack_into('<6Q', arguments, 0x28, framebuffer, 1, width * 4, width, height, 32)
    machine.mem_write(boot_args, bytes(arguments))
    machine.reg_write(arm64_const.UC_ARM64_REG_PSTATE, 0x3c5)
    machine.reg_write(arm64_const.UC_ARM64_REG_X0, boot_args)
    state = {'alignment_fault': None, 'framebuffer_writes': 0, 'entry_completed': False}
    stop = physical(symbols['_start_first_cpu'])

    def code(current, address, size, context):
        if address == stop:
            state['entry_completed'] = True
            current.emu_stop()

    def access(current, kind, address, size, value, context):
        alignment = min(size, 8)
        if address % alignment:
            pc = current.reg_read(arm64_const.UC_ARM64_REG_PC)
            state['alignment_fault'] = {
                'pc_physical': hex(pc), 'pc_linked': hex(pc - physical_base + virtual_base),
                'address_physical': hex(address), 'address_linked': hex(address - physical_base + virtual_base),
                'access_bytes': size, 'write': kind == UC_MEM_WRITE,
                'instruction_hex': bytes(current.mem_read(pc, 4)).hex(),
            }
            current.emu_stop()
        if kind == UC_MEM_WRITE and framebuffer <= address < framebuffer + framebuffer_bytes:
            state['framebuffer_writes'] += 1

    machine.hook_add(UC_HOOK_CODE, code)
    machine.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, access)
    try:
        machine.emu_start(physical(symbols['_early_boot_progress_entry']), stop, count=12000000)
    except UcError as error:
        raise AssertionError(f'Unexpected emulator error at {machine.reg_read(arm64_const.UC_ARM64_REG_PC):#x}: {error}') from error
    state['entry_completed'] |= machine.reg_read(arm64_const.UC_ARM64_REG_PC) == stop
    state.update({
        'kernel': str(path), 'kernel_sha256': hashlib.sha256(data).hexdigest(),
        'claims_linked_address': hex(symbols['_ui_fault_claims']) if '_ui_fault_claims' in symbols else None,
        'actual_linked_arm64_instructions': True,
        'physical_execution_before_mmu': True,
        'alignment_enforced_by_memory_hooks': True,
        'hardware_tested': False,
    })
    return state


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path)
    parser.add_argument('--expect-unaligned', action='store_true')
    parser.add_argument('--report', type=Path)
    arguments = parser.parse_args()
    report = execute(arguments.kernel)
    if arguments.expect_unaligned:
        assert report['alignment_fault'] and not report['entry_completed'], report
        assert report['framebuffer_writes'] == 0, report
    else:
        assert report['entry_completed'] and not report['alignment_fault'], report
        assert report['framebuffer_writes'] > 0, report
    if arguments.report:
        arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
