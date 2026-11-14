import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def segments(raw):
    count, command_bytes = struct.unpack_from('<II', raw, 16)
    cursor = 32
    result = {}
    for unused in range(count):
        command, size = struct.unpack_from('<II', raw, cursor)
        if command == 0x19:
            name = raw[cursor + 8:cursor + 24].rstrip(b'\0').decode()
            result[name] = struct.unpack_from('<QQQQii', raw, cursor + 24)
        cursor += size
    assert cursor == 32 + command_bytes
    return cursor, result


def main(kernel, analysis, command):
    original = kernel.read_bytes()
    debug = kernel.with_name('kernel.unstripped.macho')
    shutil.copyfile(kernel, debug)
    stripped = kernel.with_name('kernel.stripped.macho')
    command('kernel-strip-debug', ['xcrun', 'strip', '-S', '-o', str(stripped), str(debug)])
    candidate = stripped.read_bytes()
    old_header, old_segments = segments(original)
    new_header, new_segments = segments(candidate)
    assert set(old_segments) == set(new_segments)
    checked = {}
    for name, image in old_segments.items():
        if name == '__LINKEDIT':
            continue
        assert new_segments[name] == image, name
        address, memory_bytes, offset, file_bytes, maximum, initial = image
        skip = max(old_header, new_header) if offset == 0 else 0
        assert original[offset + skip:offset + file_bytes] == candidate[offset + skip:offset + file_bytes], name
        checked[name] = dict(address=address, memory_bytes=memory_bytes,
            file_bytes=file_bytes, contents_sha256=digest(original[offset + skip:offset + file_bytes]))
    assert len(candidate) < len(original)
    report = dict(unstripped_sha256=digest(original), stripped_sha256=digest(candidate),
        unstripped_bytes=len(original), stripped_bytes=len(candidate),
        code_data_addresses_permissions_and_contents_unchanged=True,
        debug_kernel=str(debug), checked_segments=checked)
    (analysis / 'kernel-debug-strip.json').write_text(json.dumps(report, indent=2) + '\n')
    stripped.replace(kernel)
    return report

