import hashlib
import json
from pathlib import Path
import runpy
import struct

from capstone import Cs, CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN

ROOT = Path(__file__).resolve().parents[2]
ANALYSIS = ROOT / 'out/current/run225/analysis'


def main():
    main_path = ROOT / 'out/current/run93/analysis/cache-21H461/dyld_shared_cache_arm64'
    raw = main_path.read_bytes()
    qualifier = runpy.run_path(str(ROOT / 'patches/run93/analyze-hardware.py'))['qualify']
    qualifier(raw, main_path.name)
    offset, count = struct.unpack_from('<II', raw, 392)
    expected = {}
    for index in range(count):
        uuid, unused, suffix = struct.unpack_from('<16sQ32s', raw, offset + index * 56)
        expected['dyld_shared_cache_arm64' + suffix.rstrip(b'\0').decode()] = uuid.hex()
    inputs = [ROOT / 'out/current/run225/reference/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64.05']
    reference = ROOT / 'out/current/run183/reference/System/Library/Caches/com.apple.dyld'
    inputs.extend(reference / name for name in ('dyld_shared_cache_arm64.34.dyldlinkedit', 'dyld_shared_cache_arm64.52.dyldlinkedit'))
    mappings = []
    qualified = []
    for path in inputs:
        data = path.read_bytes()
        qualifier.__globals__['EXPECTED'][path.name] = (expected[path.name], None)
        qualified.append(dict(path=str(path.relative_to(ROOT)), **qualifier(data, path.name)))
        offset, count = struct.unpack_from('<II', data, 16)
        for index in range(count):
            address, size, fileoff, _, _ = struct.unpack_from('<QQQII', data, offset + index * 32)
            mappings.append((address, size, fileoff, data))

    def read(address, count):
        matches = [(fileoff + address - base, data) for base, size, fileoff, data in mappings
                   if base <= address and count <= base + size - address]
        assert len(matches) == 1, (hex(address), count)
        offset, data = matches[0]
        return data[offset:offset + count]

    def uleb(data, offset):
        result = shift = 0
        while True:
            assert offset < len(data) and shift < 64
            byte = data[offset]
            offset += 1
            result |= (byte & 127) << shift
            if not byte & 128:
                return result, offset
            shift += 7

    offset, count = struct.unpack_from('<QQ', raw, 136)
    images = []
    for index in range(count):
        _, address, _, path_offset = struct.unpack_from('<16sQII', raw, offset + index * 32)
        path = raw[path_offset:raw.index(0, path_offset)].decode()
        if '/IOKit.framework/' in path:
            images.append((address, path))
    assert len(images) == 1
    address, path = images[0]
    header = read(address, 32)
    assert struct.unpack_from('<I', header)[0] == 0xfeedfacf
    count, size = struct.unpack_from('<II', header, 16)
    commands = read(address + 32, size)
    cursor = 0
    linkedit = exports = None
    for index in range(count):
        command, size = struct.unpack_from('<II', commands, cursor)
        if command == 0x19 and commands[cursor + 8:cursor + 24].rstrip(b'\0') == b'__LINKEDIT':
            vmaddr, _, fileoff, _ = struct.unpack_from('<QQQQ', commands, cursor + 24)
            linkedit = (vmaddr, fileoff)
        if command == 0x80000033:
            exports = struct.unpack_from('<II', commands, cursor + 8)
        if command in (0x22, 0x80000022):
            exports = struct.unpack_from('<II', commands, cursor + 40)
        cursor += size
    assert linkedit and exports
    trie = read(linkedit[0] + exports[0] - linkedit[1], exports[1])
    pending = [('', 0)]
    symbols = {}
    while pending:
        prefix, node = pending.pop()
        terminal, cursor = uleb(trie, node)
        end = cursor + terminal
        if terminal:
            flags, value_offset = uleb(trie, cursor)
            value, _ = uleb(trie, value_offset)
            if not flags & 8:
                symbols[prefix] = address + value
        cursor = end + 1
        for index in range(trie[end]):
            end = trie.index(0, cursor)
            suffix = trie[cursor:end].decode()
            target, cursor = uleb(trie, end + 1)
            pending.append((prefix + suffix, target))
    disassembler = Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN)
    wanted = ('_IOConnectMapMemory64', '_IOConnectMapMemory', '_IOConnectCallStructMethod', '_IOConnectCallMethod', '_io_connect_map_memory_into_task')
    result = dict(image=path, inputs=qualified, symbols={name: hex(symbols[name]) for name in wanted if name in symbols}, instructions={})
    for name in wanted:
        if name not in symbols:
            continue
        start = symbols[name]
        later = [value for value in symbols.values() if value > start]
        length = min(768, min(later) - start) if later else 768
        code = read(start, length)
        result['instructions'][name] = [f'{instruction.address:x}: {instruction.mnemonic} {instruction.op_str}'
                                        for instruction in disassembler.disasm(code, start)]
        result.setdefault('code_sha256', {})[name] = hashlib.sha256(code).hexdigest()
        instructions = list(disassembler.disasm(code, start))
        if name == '_IOConnectMapMemory64' and instructions[0].mnemonic == 'b':
            target = int(instructions[0].op_str.removeprefix('#'), 0)
            code = read(target, 512)
            result['instructions'][name + '@body'] = [f'{instruction.address:x}: {instruction.mnemonic} {instruction.op_str}'
                                                       for instruction in disassembler.disasm(code, target)]
            result['code_sha256'][name + '@body'] = hashlib.sha256(code).hexdigest()
    (ANALYSIS / 'iokit-map-disassembly.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
