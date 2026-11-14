import json
import os
from pathlib import Path
import runpy
import struct
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run205'
ANALYSIS = CURRENT / 'analysis'
REFERENCE = DEVICE / 'out/current/run183/reference/System/Library/Caches/com.apple.dyld'


def main():
    original = DEVICE / 'out/current/run93/analysis/cache-21H461/dyld_shared_cache_arm64'
    raw = original.read_bytes()
    qualifier = runpy.run_path(str(DEVICE / 'patches/run93/analyze-hardware.py'))['qualify']
    qualifier(raw, 'dyld_shared_cache_arm64')
    offset, count = struct.unpack_from('<II', raw, 392)
    subcaches = {}
    for index in range(count):
        uuid, vmoffset, suffix = struct.unpack_from('<16sQ32s', raw, offset + index * 56)
        subcaches[suffix.rstrip(b'\0').decode()] = uuid.hex()
    suffixes = ('.03', '.13', '.52.dyldlinkedit')
    names = ['dyld_shared_cache_arm64' + suffix for suffix in suffixes]
    if not all((REFERENCE / name).is_file() for name in names):
        command = ['7z', 'x', '-y', '-spd', '-o' + str(CURRENT / 'reference'),
            str(DEVICE / 'out/ipsw/21H461/044-76034-038.dmg')] + ['System/Library/Caches/com.apple.dyld/' + name for name in names]
        result = subprocess.run(command, capture_output=True, text=True)
        (ANALYSIS / 'framework-extract.log').write_text(result.stdout + result.stderr)
        assert result.returncode in (0, 2)
    for name in names:
        path = REFERENCE / name
        if path.stat().st_size == 0:
            decoded = path.with_name(path.name + '.decoded')
            decoder = DEVICE / 'out/reference-zbitmap/target/release/decmpfs-decode'
            subprocess.run([str(decoder), str(path), str(decoded)], check=True)
            os.replace(decoded, path)
    inputs = []
    mappings = []
    for suffix, name in zip(suffixes, names):
        path = REFERENCE / name
        data = path.read_bytes()
        qualifier.__globals__['EXPECTED'][name] = (subcaches[suffix], None)
        inputs.append(dict(path=str(path.relative_to(DEVICE)), **qualifier(data, name)))
        mapping_offset, mapping_count = struct.unpack_from('<II', data, 16)
        for index in range(mapping_count):
            address, size, fileoff, _, _ = struct.unpack_from('<QQQII', data, mapping_offset + index * 32)
            mappings.append((address, size, fileoff, data))

    def read(address, count):
        matches = [(fileoff + address - start, data) for start, size, fileoff, data in mappings
                   if start <= address and count <= start + size - address]
        assert len(matches) == 1, (hex(address), count)
        offset, data = matches[0]
        assert offset + count <= len(data)
        return data[offset:offset + count]

    def uleb(data, offset):
        value = shift = 0
        while True:
            assert offset < len(data) and shift < 64
            byte = data[offset]
            offset += 1
            value |= (byte & 127) << shift
            if not byte & 128:
                return value, offset
            shift += 7

    text_offset, text_count = struct.unpack_from('<QQ', raw, 136)
    report = {}
    for index in range(text_count):
        _, address, _, path_offset = struct.unpack_from('<16sQII', raw, text_offset + index * 32)
        name = raw[path_offset:raw.index(b'\0', path_offset)].decode()
        if '/IOSurface.framework/' not in name and '/CoreFoundation.framework/' not in name:
            continue
        header = read(address, 32)
        assert struct.unpack_from('<I', header)[0] == 0xfeedfacf
        command_count, command_bytes = struct.unpack_from('<II', header, 16)
        commands = read(address + 32, command_bytes)
        cursor = 0
        linkedit = export_range = None
        for command_index in range(command_count):
            command, size = struct.unpack_from('<II', commands, cursor)
            if command == 0x19 and commands[cursor + 8:cursor + 24].rstrip(b'\0') == b'__LINKEDIT':
                vmaddr, _, fileoff, _ = struct.unpack_from('<QQQQ', commands, cursor + 24)
                linkedit = (vmaddr, fileoff)
            if command == 0x80000033:
                export_range = struct.unpack_from('<II', commands, cursor + 8)
            if command in (0x22, 0x80000022):
                export_range = struct.unpack_from('<II', commands, cursor + 40)
            assert size >= 8 and cursor + size <= len(commands)
            cursor += size
        assert linkedit and export_range
        data = read(linkedit[0] + export_range[0] - linkedit[1], export_range[1])
        pending = [('', 0)]
        exports = {}
        while pending:
            prefix, node = pending.pop()
            terminal, cursor = uleb(data, node)
            end = cursor + terminal
            if terminal:
                flags, value_offset = uleb(data, cursor)
                value, _ = uleb(data, value_offset)
                exports[prefix] = dict(flags=flags, value=value)
            assert end < len(data)
            children = data[end]
            cursor = end + 1
            for child in range(children):
                end = data.index(0, cursor)
                suffix = data[cursor:end].decode()
                target, cursor = uleb(data, end + 1)
                pending.append((prefix + suffix, target))
        framework = name.split('.framework/')[0].rsplit('/', 1)[1]
        stub = (CURRENT / 'user/stubs' / (framework + '.framework') / (framework + '.tbd')).read_text()
        required = stub.split('symbols: [ ', 1)[1].split(' ]', 1)[0].split(', ')
        assert all(symbol in exports for symbol in required), (name, set(required) - set(exports))
        report[name] = {symbol: exports[symbol] for symbol in required}
    assert len(report) == 2
    result = dict(actual_original_export_tries_checked=True, original_subcache_uuid_and_page_signatures_verified=True,
        inputs=inputs, exports=report, hardware_tested=False)
    (ANALYSIS / 'target-framework-symbols.json').write_text(json.dumps(result, indent=2) + '\n')
    return result


if __name__ == '__main__':
    main()

