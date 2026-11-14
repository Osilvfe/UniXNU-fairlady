#!/usr/bin/env python3
"""Resolve photographed return addresses against the original 21H461 symbols."""
import argparse
import bisect
import hashlib
import json
import mmap
from pathlib import Path
import struct


ROOT = Path(__file__).resolve().parents[2]
ANALYSIS = ROOT / 'out/current/run93/analysis'
CACHE = ANALYSIS / 'cache-21H461'
EXPECTED = {
    'dyld_shared_cache_arm64': ('590d839a82d230f1a17d0cc053420f73', None),
    'dyld_shared_cache_arm64.symbols': ('a1a859a2479c31998a34f4afbd808cf5',
                                       '1126abcd7cbb76957c489ed5a1e2b7bd278b1758bb5b0ff26c32d220480f0b37'),
}


def qualify(data, name):
    if data[:16].rstrip(b'\0') != b'dyld_v1   arm64':
        raise ValueError('Require original ordinary ARM64 cache')
    expected_uuid, expected_sha = EXPECTED[name]
    digest = hashlib.sha256(data).hexdigest()
    if data[88:104].hex() != expected_uuid or expected_sha and digest != expected_sha:
        raise ValueError('Wrong 21H461 input or decoded contents')
    signature_offset, signature_size = struct.unpack_from('<QQ', data, 40)
    signature = data[signature_offset:signature_offset + signature_size]
    magic, length, count = struct.unpack_from('>III', signature)
    if magic != 0xfade0cc0 or not 12 + count * 8 <= length <= len(signature):
        raise ValueError('Invalid original signature')
    directories = []
    for index in range(count):
        slot, offset = struct.unpack_from('>II', signature, 12 + index * 8)
        magic, size = struct.unpack_from('>II', signature, offset)
        if magic != 0xfade0c02:
            continue
        directory = signature[offset:offset + size]
        hash_offset, _, _, slots, limit = struct.unpack_from('>5I', directory, 16)
        hash_size, hash_type, _, page_shift = struct.unpack_from('4B', directory, 36)
        if (hash_size, hash_type, page_shift) != (32, 2, 14):
            raise ValueError('Require original SHA256 / 16 KiB CodeDirectory')
        page_size = 1 << page_shift
        if limit != signature_offset or slots != (limit + page_size - 1) // page_size:
            raise ValueError('Unexpected signed coverage')
        if hash_offset + slots * hash_size > size:
            raise ValueError('Truncated code hashes')
        for page in range(slots):
            actual = hashlib.sha256(data[page * page_size:min((page + 1) * page_size, limit)]).digest()
            if actual != directory[hash_offset + page * hash_size:hash_offset + (page + 1) * hash_size]:
                raise ValueError(f'Original code page mismatch: {name}, {page}')
        directories.append(dict(slot=slot, cdhash=hashlib.sha256(directory).digest()[:20].hex(),
                                verified_pages=slots, page_bytes=page_size))
    if not directories:
        raise ValueError('No original code hashes')
    return dict(bytes=len(data), sha256=digest, uuid=expected_uuid, code_directories=directories)


def photographed_address(raw):
    address = int(raw, 16)
    if not 0x100000000 <= address < 0x8000000000 or address % 4:
        raise ValueError('Invalid photographed native return address: ' + raw)
    return address


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, default=Path(__file__).parent / 'hardware-20261029-1805.json')
    parser.add_argument('--output', type=Path)
    arguments = parser.parse_args()
    report = json.loads(arguments.input.read_text())
    if report['run'] not in (93, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104) or report['build'] != '21H461':
        raise ValueError('Require Run93, Run95, Run96, Run97, Run98, Run99, Run100, Run101, Run102, Run103 or Run104 / 21H461 photographed evidence')
    main_cache = (CACHE / 'dyld_shared_cache_arm64').read_bytes()
    inputs = {'dyld_shared_cache_arm64': qualify(main_cache, 'dyld_shared_cache_arm64')}
    text_offset, text_count = struct.unpack_from('<QQ', main_cache, 136)
    region, _, max_slide = struct.unpack_from('<3Q', main_cache, 224)
    slide = int(report['cache_slide'], 16)
    if not 0 <= slide <= max_slide or slide % 4096:
        raise ValueError('Invalid photographed slide')
    images = []
    for index in range(text_count):
        _, address, size, path = struct.unpack_from('<16sQII', main_cache, text_offset + index * 32)
        images.append((address, size, main_cache[path:main_cache.index(b'\0', path)].decode()))
    with (CACHE / 'dyld_shared_cache_arm64.symbols').open('rb') as stream:
        with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as symbols:
            inputs['dyld_shared_cache_arm64.symbols'] = qualify(symbols, 'dyld_shared_cache_arm64.symbols')
            if symbols[88:104] != main_cache[400:416]:
                raise ValueError('Main/symbol UUID mismatch')
            base, length = struct.unpack_from('<QQ', symbols, 72)
            no, nc, so, ss, eo, ec = struct.unpack_from('<6I', symbols, base)
            if max(no + nc * 16, so + ss, eo + ec * 16) > length:
                raise ValueError('Local symbol table exceeds declared extent')
            entries = dict((image, (start, count)) for image, start, count in
                           (struct.unpack_from('<QII', symbols, base + eo + index * 16) for index in range(ec)))
            tables = {}
            for page in report['stack_pages']:
                frames = []
                for offset, raw in enumerate(page['addresses']):
                    address = photographed_address(raw) - slide - 4
                    matches = [item for item in images if item[0] <= address < item[0] + item[1]]
                    if not matches:
                        frames.append(dict(index=page['page'] + offset, photographed_lr='0x' + raw,
                                           lookup_address=hex(address), image=None,
                                           unresolved_reason='Outside shared-cache image text; executable symbols not available'))
                        continue
                    image, = matches
                    if image[0] not in tables:
                        start, count = entries[image[0] - region]
                        if start + count > nc:
                            raise ValueError('Symbol entry exceeds nlist table')
                        table = []
                        for index in range(start, start + count):
                            name, kind, section, _, value = struct.unpack_from('<IBBHQ', symbols, base + no + index * 16)
                            if not kind & 0xe0 and kind & 0xe == 0xe and section and image[0] <= value < image[0] + image[1]:
                                if name >= ss:
                                    raise ValueError('Symbol name exceeds string table')
                                table.append((value, name))
                        tables[image[0]] = sorted(table)
                    table = tables[image[0]]
                    index = bisect.bisect_right(table, (address, 0xffffffff)) - 1
                    frame = dict(index=page['page'] + offset, photographed_lr='0x' + raw,
                                 lookup_address=hex(address), image=image[2])
                    if index >= 0:
                        value, name = table[index]
                        start = base + so + name
                        end = symbols.find(b'\0', start, base + so + ss)
                        if end < start:
                            raise ValueError('Unterminated local symbol')
                        frame.update(nearest_local_symbol=symbols[start:end].decode(), offset=hex(address - value))
                    frames.append(frame)
                page['symbolicated_frames'] = frames
    for photo in report['photos']:
        with (ROOT / report['photo_directory'] / photo['name']).open('rb') as stream:
            photo['sha256'] = hashlib.file_digest(stream, 'sha256').hexdigest()
    report.update(inputs=inputs, symbols_uuid_matches=True, return_address_adjustment=-4,
                  exact_function_bounds_verified=False, seeding_completion_proven=False,
                  first_frame_proven=any(photo.get('nonblank_system_ui_visible') is True for photo in report['photos']),
                  phone_operated=False)
    output = arguments.output or ROOT / f'out/current/run{report["run"]}/analysis' / arguments.input.name
    output.write_text(json.dumps(report, indent=2) + '\n')
    print(f'PASS: {len(report["photos"])} photos, original cache page hashes, symbol UUID and photographed slide')
    print(output)
    for page in report['stack_pages']:
        print(page['role'], page.get('generation', ''), page['page'],
              [frame.get('nearest_local_symbol') for frame in page['symbolicated_frames']])


if __name__ == '__main__':
    main()
