#!/usr/bin/env python3
"""Reject source-built fairlady kernels without native 4K signature support."""

import argparse
import hashlib
import json
import struct
from pathlib import Path


REQUIRED = (
    '_cs_native4k_hash_cache_version',
    '_cs_native4k_prepare',
    '_cs_native4k_full_blocks',
    '_cs_native4k_page_checks',
    '_cs_native4k_ready_blobs',
)


def read_macho(data):
    def unpack(layout, offset):
        if offset < 0 or offset + struct.calcsize(layout) > len(data):
            raise ValueError('truncated Mach-O')
        return struct.unpack_from(layout, data, offset)

    magic, architecture, subtype, filetype, count, size, flags, reserved = unpack('<8I', 0)
    if magic != 0xfeedfacf or architecture != 0x100000c:
        raise ValueError('expected a little-endian ARM64 Mach-O')
    if size > len(data) - 32:
        raise ValueError('truncated load commands')
    segments, tables = [], []
    offset = 32
    for command_index in range(count):
        command, command_size = unpack('<II', offset)
        if command_size < 8 or offset + command_size > 32 + size:
            raise ValueError('invalid load command size')
        if command == 0x19:
            if command_size < 72:
                raise ValueError('truncated segment command')
            address, virtual_size, file_offset, file_size, maxprot, initprot = unpack('<4Q2I', offset + 24)
            if file_size > virtual_size or file_offset + file_size > len(data):
                raise ValueError('invalid segment bounds')
            segments.append((address, virtual_size, file_offset, file_size, initprot))
        elif command == 2:
            if command_size < 24:
                raise ValueError('truncated symbol command')
            tables.append(unpack('<4I', offset + 8))
        offset += command_size
    if offset != 32 + size or len(tables) != 1:
        raise ValueError('expected complete load commands and one symbol table')
    symbol_offset, symbol_count, string_offset, string_size = tables[0]
    if symbol_offset + symbol_count * 16 > len(data) or string_offset + string_size > len(data):
        raise ValueError('truncated symbol table')
    strings = data[string_offset:string_offset + string_size]
    symbols = {}
    for symbol_index in range(symbol_count):
        name_offset, kind, section, description, address = unpack('<IBBHQ', symbol_offset + symbol_index * 16)
        if kind & 0xe0 or kind & 0x0e != 0x0e or not section:
            continue
        end = strings.find(b'\0', name_offset)
        if name_offset >= string_size or end < 0:
            raise ValueError('invalid symbol name')
        name = strings[name_offset:end].decode('utf-8', errors='replace')
        if name in REQUIRED and name in symbols:
            raise ValueError(f'duplicate feature symbol: {name}')
        symbols[name] = address
    return segments, symbols


def check_features(data):
    segments, symbols = read_macho(data)
    if struct.unpack_from('<I', data, 12)[0] != 2:
        raise ValueError('expected an executable kernel, not a relocatable object')
    missing = [name for name in REQUIRED if name not in symbols]
    if missing:
        raise ValueError('missing native signature hash-cache support: ' + ', '.join(missing))
    for name in REQUIRED:
        address = symbols[name]
        executable = name == '_cs_native4k_prepare'
        file_backed = executable or name == REQUIRED[0]
        width = 4 if file_backed else 8
        matches = [segment for segment in segments
                   if segment[0] <= address and address + width <= segment[0] + segment[3 if file_backed else 1]]
        if len(matches) != 1:
            raise ValueError(f'feature symbol has no unique {"file-backed" if file_backed else "virtual"} mapping: {name}')
        base, virtual_size, file_offset, file_size, protection = matches[0]
        if executable and not protection & 4:
            raise ValueError('native signature preparation is not in executable memory')
        if name == REQUIRED[0]:
            version = struct.unpack_from('<I', data, file_offset + address - base)[0]
            if version != 1:
                raise ValueError(f'unsupported native signature hash-cache version: {version}')
    return {
        'kernel_sha256': hashlib.sha256(data).hexdigest(),
        'native_signature_hash_cache_version': version,
        'symbols': {name: hex(symbols[name]) for name in REQUIRED},
        'runtime_validation_observed': False,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path)
    parser.add_argument('--report', type=Path)
    arguments = parser.parse_args()
    try:
        report = check_features(arguments.kernel.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f'FAIL: {error}\n')
    output = json.dumps(report, indent=2) + '\n'
    if arguments.report:
        arguments.report.write_text(output)
    print(output, end='')


if __name__ == '__main__':
    main()
