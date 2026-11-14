#!/usr/bin/env python3
"""Add a bounded native-4K signature hash side table to the verified Run 36 kernel."""

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path


RUN36_SHA256 = 'd9fcce62a646704eebcb245034fab6eccc304ef6e2641661c43e4033739828e9'
CODE_CAVE_ADDRESS = 0xfffffff0049be800
CODE_CAVE_LIMIT = 0xfffffff0049e9000
STATS_ADDRESS = 0xfffffff007bb9700
TABLE_ADDRESS = 0xfffffff007bb9800
TABLE_SIZE = 64 * 96
CODEDIRECTORY_GATE_ADDRESS = 0xfffffff007749a7c
UBC_ADD_ADDRESS = 0xfffffff007746ef4
VALIDATE_HASH_ADDRESS = 0xfffffff007748f3c

EXPECTED_GATE = bytes.fromhex('2411487a')
NATIVE_GATE = bytes.fromhex('04194e7a')
EXPECTED_UBC_PROLOGUE = bytes.fromhex('fc6fbaa9fa6701a9f85f02a9f65703a9')
EXPECTED_HASH_PROLOGUE = bytes.fromhex('fc6fbaa9fa6701a9f85f02a9f65703a9')

REQUIRED_SYMBOLS = {
    'N4K_ADDR_KERNEL_MAP': '_kernel_map',
    'N4K_ADDR_KMEM_ALLOC': '_kmem_alloc',
    'N4K_ADDR_KMEM_FREE': '_kmem_free',
    'N4K_ADDR_VM_MAP_PROTECT': '_vm_map_protect',
    'N4K_ADDR_VALIDATE_CSBLOB': '_cs_validate_csblob',
    'N4K_ADDR_VFS_CONTEXT_CURRENT': '_vfs_context_current',
    'N4K_ADDR_VFS_CONTEXT_UCRED': '_vfs_context_ucred',
    'N4K_ADDR_CURRENT_PROC': '_current_proc',
    'N4K_ADDR_VN_RDWR': '_vn_rdwr',
    'N4K_ADDR_PRINTF': '_printf',
    'N4K_ADDR_CS_HASH_SHA1': '_cs_hash_sha1',
    'N4K_ADDR_CS_HASH_SHA256': '_cs_hash_sha256',
    'N4K_ADDR_CS_HASH_SHA256_TRUNCATE': '_cs_hash_sha256_truncate',
    'N4K_ADDR_CS_HASH_SHA384': '_cs_hash_sha384',
}


def parse_macho(data):
    if data[:4] != bytes.fromhex('cffaedfe'):
        raise ValueError('expected a little-endian Mach-O 64 image')
    command_count = struct.unpack_from('<I', data, 16)[0]
    offset = 32
    segments = {}
    symbol_table = None
    for _ in range(command_count):
        command, size = struct.unpack_from('<II', data, offset)
        if size < 8 or offset + size > len(data):
            raise ValueError('invalid Mach-O load command')
        if command == 0x19:
            fields = struct.unpack_from('<II16sQQQQIIII', data, offset)
            name = fields[2].rstrip(b'\0').decode('ascii')
            segments[name] = {
                'address': fields[3], 'virtual_size': fields[4],
                'offset': fields[5], 'file_size': fields[6],
                'max_protection': fields[7], 'initial_protection': fields[8],
            }
        elif command == 0x2:
            symbol_table = struct.unpack_from('<IIII', data, offset + 8)
        offset += size
    if symbol_table is None:
        raise ValueError('kernel has no symbol table')
    symbol_offset, symbol_count, string_offset, string_size = symbol_table
    strings = data[string_offset:string_offset + string_size]
    symbols = {}
    for index in range(symbol_count):
        name_offset, _kind, _section, _description, value = struct.unpack_from(
            '<IBBHQ', data, symbol_offset + index * 16)
        if name_offset >= len(strings):
            continue
        end = strings.find(b'\0', name_offset)
        if end < 0:
            continue
        name = strings[name_offset:end].decode('ascii', errors='ignore')
        if name:
            symbols[name] = value
    return segments, symbols


def address_offset(segments, address, size=1):
    for segment in segments.values():
        start = segment['address']
        backed_end = start + segment['file_size']
        if start <= address and address + size <= backed_end:
            return segment['offset'] + address - start
    raise ValueError(f'address {address:#x} is not file-backed')


def patch_at(data, segments, address, expected, replacement, label):
    offset = address_offset(segments, address, len(replacement))
    actual = bytes(data[offset:offset + len(expected)])
    if actual != expected:
        raise ValueError(f'{label} mismatch at {address:#x}: {actual.hex()}')
    data[offset:offset + len(replacement)] = replacement


def absolute_detour(target):
    return struct.pack('<IIQ', 0x58000050, 0xd61f0200, target)


def tool(name):
    path = shutil.which(name)
    if path is None:
        raise ValueError(f'missing build tool: {name}')
    return path


def build_injection(symbols, scratch):
    definitions = {
        macro: symbols[symbol]
        for macro, symbol in REQUIRED_SYMBOLS.items()
        if symbol in symbols
    }
    missing = [symbol for symbol in REQUIRED_SYMBOLS.values() if symbol not in symbols]
    if missing:
        raise ValueError('missing kernel symbols: ' + ', '.join(missing))
    definitions.update({
        'N4K_TABLE_ADDRESS': TABLE_ADDRESS,
        'N4K_STATS_ADDRESS': STATS_ADDRESS,
        'N4K_ORIGINAL_UBC_CONTINUE': UBC_ADD_ADDRESS + 16,
        'N4K_ORIGINAL_HASH_CONTINUE': VALIDATE_HASH_ADDRESS + 16,
    })
    header = scratch / 'native4k-addresses.h'
    header.write_text('\n'.join(
        f'#define {name} 0x{value:x}ULL' for name, value in definitions.items()) + '\n')
    trampolines = scratch / 'native4k-trampolines.S'
    trampolines.write_text('''
#include "native4k-addresses.h"
.section .text.n4k_trampolines,"ax",%progbits
.balign 16
.global n4k_original_ubc_add
.type n4k_original_ubc_add,%function
n4k_original_ubc_add:
    stp x28, x27, [sp, #-0x60]!
    stp x26, x25, [sp, #0x10]
    stp x24, x23, [sp, #0x20]
    stp x22, x21, [sp, #0x30]
    ldr x16, 1f
    br x16
    .balign 8
1:  .quad N4K_ORIGINAL_UBC_CONTINUE
.size n4k_original_ubc_add, .-n4k_original_ubc_add

.balign 16
.global n4k_original_validate_hash
.type n4k_original_validate_hash,%function
n4k_original_validate_hash:
    stp x28, x27, [sp, #-0x60]!
    stp x26, x25, [sp, #0x10]
    stp x24, x23, [sp, #0x20]
    stp x22, x21, [sp, #0x30]
    ldr x16, 1f
    br x16
    .balign 8
1:  .quad N4K_ORIGINAL_HASH_CONTINUE
.size n4k_original_validate_hash, .-n4k_original_validate_hash
''')
    linker = scratch / 'native4k.ld'
    linker.write_text(f'''
ENTRY(native_ubc_cs_blob_add)
SECTIONS
{{
  . = 0x{CODE_CAVE_ADDRESS:x};
  .native : ALIGN(16)
  {{
    KEEP(*(.text*))
    KEEP(*(.rodata*))
  }}
  /DISCARD/ : {{ *(.comment*) *(.note*) *(.eh_frame*) }}
}}
''')
    source = Path(__file__).with_name('fairlady-native4k-cache.c')
    c_object = scratch / 'native4k-cache.o'
    asm_object = scratch / 'native4k-trampolines.o'
    image = scratch / 'native4k.elf'
    binary = scratch / 'native4k.bin'
    common = [
        tool('clang'), '-target', 'aarch64-none-elf', '-Oz', '-ffreestanding',
        '-fno-builtin', '-fno-stack-protector', '-fno-unwind-tables',
        '-fno-asynchronous-unwind-tables', '-fno-pic', '-mno-outline-atomics',
        '-fno-ident', '-Wall', '-Wextra', '-Werror', '-I', str(scratch),
    ]
    subprocess.run([*common, '-c', source, '-include', header, '-o', c_object], check=True)
    subprocess.run([*common, '-c', trampolines, '-o', asm_object], check=True)
    subprocess.run([
        tool('ld.lld'), '-m', 'aarch64elf', '--build-id=none', '-T', linker,
        c_object, asm_object, '-o', image,
    ], check=True)
    subprocess.run([
        tool('llvm-objcopy'), '-O', 'binary', '--only-section=.native', image, binary,
    ], check=True)
    code = binary.read_bytes()
    if not code or CODE_CAVE_ADDRESS + len(code) > CODE_CAVE_LIMIT:
        raise ValueError(f'injection size {len(code)} exceeds the verified code cave')
    symbol_output = subprocess.check_output(
        [tool('llvm-nm'), '-n', '--defined-only', image], text=True)
    injection_symbols = {}
    for line in symbol_output.splitlines():
        fields = line.split()
        if len(fields) == 3:
            injection_symbols[fields[2]] = int(fields[0], 16)
    required = {'native_ubc_cs_blob_add', 'native_validate_hash',
                'n4k_original_ubc_add', 'n4k_original_validate_hash'}
    if not required <= injection_symbols.keys():
        raise ValueError('linked injection is missing entry points')
    return code, injection_symbols


def patch_kernel(input_path, output_path, report_path=None):
    original = input_path.read_bytes()
    digest = hashlib.sha256(original).hexdigest()
    if digest != RUN36_SHA256:
        raise ValueError(f'input SHA256 {digest} is not the verified Run 36 kernel')
    segments, symbols = parse_macho(original)
    data_segment = segments.get('__DATA')
    code_segment = segments.get('__PLK_TEXT_EXEC')
    if data_segment is None or code_segment is None:
        raise ValueError('required kernel segments are missing')
    if not (data_segment['address'] + data_segment['file_size'] <= STATS_ADDRESS and
            TABLE_ADDRESS + TABLE_SIZE <= data_segment['address'] + data_segment['virtual_size']):
        raise ValueError('native4k state does not fit the verified __DATA zerofill tail')
    if not (code_segment['address'] <= CODE_CAVE_ADDRESS < CODE_CAVE_LIMIT <=
            code_segment['address'] + code_segment['file_size']):
        raise ValueError('native4k injection does not fit __PLK_TEXT_EXEC')

    with tempfile.TemporaryDirectory(prefix='fairlady-native4k-') as scratch_name:
        code, injection_symbols = build_injection(symbols, Path(scratch_name))

    result = bytearray(original)
    cave_offset = address_offset(segments, CODE_CAVE_ADDRESS, len(code))
    if any(result[cave_offset:cave_offset + len(code)]):
        raise ValueError('verified injection cave is no longer empty')
    result[cave_offset:cave_offset + len(code)] = code
    patch_at(result, segments, CODEDIRECTORY_GATE_ADDRESS, EXPECTED_GATE, NATIVE_GATE,
             'CodeDirectory page-size gate')
    patch_at(result, segments, UBC_ADD_ADDRESS, EXPECTED_UBC_PROLOGUE,
             absolute_detour(injection_symbols['native_ubc_cs_blob_add']),
             'ubc_cs_blob_add detour')
    patch_at(result, segments, VALIDATE_HASH_ADDRESS, EXPECTED_HASH_PROLOGUE,
             absolute_detour(injection_symbols['native_validate_hash']),
             'cs_validate_hash detour')
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(result)
    report = {
        'baseline': 'UniXNU-fairlady-run36-boot.img',
        'input_kernel_sha256': digest,
        'output_kernel_sha256': hashlib.sha256(result).hexdigest(),
        'output_kernel_bytes': len(result),
        'code_cave_address': f'{CODE_CAVE_ADDRESS:#x}',
        'injection_bytes': len(code),
        'stats_address': f'{STATS_ADDRESS:#x}',
        'table_address': f'{TABLE_ADDRESS:#x}',
        'table_entries': 64,
        'instruction_relocation_complete': True,
        'abi_qualified': True,
        'register_dataflow_qualified': True,
        'loadable': True,
        'runtime_qualified': False,
        'injection_symbols': {name: f'{value:#x}' for name, value in injection_symbols.items()},
        'patched_addresses': {
            'codedirectory_gate': f'{CODEDIRECTORY_GATE_ADDRESS:#x}',
            'ubc_cs_blob_add': f'{UBC_ADD_ADDRESS:#x}',
            'cs_validate_hash': f'{VALIDATE_HASH_ADDRESS:#x}',
        },
    }
    if report_path is not None:
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--report', type=Path)
    arguments = parser.parse_args()
    report = patch_kernel(arguments.input, arguments.output, arguments.report)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
