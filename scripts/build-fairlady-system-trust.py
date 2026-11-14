#!/usr/bin/env python3
"""Bundle unchanged 20H392 trust modules and audit actual userspace CodeDirectories."""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import struct


MODULE_SHA256 = (
    'b7ab28e0009900326ae685a88748008a9653e6bcbd70674135dac4eb5231ad64',
    '8aae4c42fd70770d0d211c080982b3ef9ae5cf2cf98f918fd116fadb095b3f6a',
)
INPUTS = (('StaticTrustCache', 'StaticTrustCache.img4'),
          ('Cryptex1,SystemTrustCache', 'SystemTrustCache.img4'))


def der(data, position=0):
    if position + 2 > len(data):
        raise ValueError('Truncated DER header')
    tag, length = data[position:position + 2]
    position += 2
    if length & 128:
        count = length & 127
        if not 0 < count <= 4 or position + count > len(data):
            raise ValueError('Invalid DER length')
        length = int.from_bytes(data[position:position + count], 'big')
        position += count
    if position + length > len(data):
        raise ValueError('Truncated DER payload')
    return tag, data[position:position + length], position + length


def im4p_payload(data):
    tag, sequence, end = der(data)
    fields, position = [], 0
    while position < len(sequence):
        kind, value, position = der(sequence, position)
        fields.append((kind, value))
    if (tag != 0x30 or end != len(data) or [kind for kind, _ in fields] != [0x16, 0x16, 0x16, 4]
            or fields[0][1] != b'IM4P' or fields[1][1] not in (b'trst', b'trcs')):
        raise ValueError('Expected an original trust-cache IM4P')
    return fields[3][1]


def module_entries(data):
    if len(data) < 24 or struct.unpack_from('<I', data)[0] != 2:
        raise ValueError('Expected trust-cache version 2')
    count = struct.unpack_from('<I', data, 20)[0]
    if len(data) != 24 + count * 24:
        raise ValueError('Trust-cache entry count/length mismatch')
    entries = [data[24 + index * 24:48 + index * 24] for index in range(count)]
    if any(not 1 <= entry[20] <= 4 for entry in entries):
        raise ValueError('Unknown trust-cache hash type')
    if any(left[:20] >= right[:20] for left, right in zip(entries, entries[1:])):
        raise ValueError('Trust-cache hashes must be strictly sorted')
    return entries


def check_bundle(data):
    if len(data) < 12 or struct.unpack_from('<II', data) != (2, 12):
        raise ValueError('Require exactly the original static and System modules, static first')
    second = struct.unpack_from('<I', data, 8)[0]
    if not 12 < second < len(data) or second & 3:
        raise ValueError('Invalid second module offset')
    modules = (data[12:second], data[second:])
    for module, expected in zip(modules, MODULE_SHA256):
        module_entries(module)
        if hashlib.sha256(module).hexdigest() != expected:
            raise ValueError('Trust module differs from the unchanged 20H392 input')
    return modules


def code_directories(data):
    if len(data) < 64:
        raise ValueError('Truncated signed file')
    if data.startswith(b'dyld_v1'):
        offset, length = struct.unpack_from('<QQ', data, 40)
    elif data[:4] == b'\xcf\xfa\xed\xfe':
        position, signature = 32, None
        for _ in range(struct.unpack_from('<I', data, 16)[0]):
            command, size = struct.unpack_from('<II', data, position)
            if size < 8 or position + size > len(data):
                raise ValueError('Invalid Mach-O load command')
            if command == 0x1d:
                signature = struct.unpack_from('<II', data, position + 8)
            position += size
        if signature is None:
            raise ValueError('Missing code signature')
        offset, length = signature
    else:
        raise ValueError('Expected original ARM64 Mach-O or dyld cache')
    if offset + length > len(data) or length < 12:
        raise ValueError('Invalid code signature extent')
    signature = data[offset:offset + length]
    magic, size, count = struct.unpack_from('>III', signature)
    if magic != 0xfade0cc0 or not 12 + count * 8 <= size <= length:
        raise ValueError('Invalid signature superblob')
    result = []
    for index in range(count):
        slot, start = struct.unpack_from('>II', signature, 12 + index * 8)
        if start + 8 > size:
            raise ValueError('Invalid signature slot')
        magic, length = struct.unpack_from('>II', signature, start)
        if length < 8 or start + length > size:
            raise ValueError('Invalid signature blob')
        if magic != 0xfade0c02:
            continue
        directory = signature[start:start + length]
        if length < 44 or directory[37] not in (1, 2, 3, 4):
            raise ValueError('Unsupported CodeDirectory')
        algorithm = {1: 'sha1', 2: 'sha256', 3: 'sha256', 4: 'sha384'}[directory[37]]
        result.append(dict(slot=slot, hash_type=directory[37], page_shift=directory[39],
                           cdhash=hashlib.new(algorithm, directory).digest()[:20].hex()))
    if not result:
        raise ValueError('Missing CodeDirectory')
    return result


def build(arguments):
    manifest_data = arguments.manifest.read_bytes()
    manifest = plistlib.loads(manifest_data)
    if manifest['ProductVersion'] != '16.7.16' or manifest['ProductBuildVersion'] != '20H392':
        raise ValueError('Require the actual disk build 20H392')
    identity, = [item for item in manifest['BuildIdentities'] if item['Info']['DeviceClass'] == 'd22ap'
                 and item['Info']['RestoreBehavior'] == 'Erase']
    modules, inputs = [], []
    for component, filename in INPUTS:
        content = (arguments.seeds / filename).read_bytes()
        entry = identity['Manifest'][component]
        digest = entry['Digest']
        algorithm = {20: 'sha1', 32: 'sha256', 48: 'sha384'}[len(digest)]
        if hashlib.new(algorithm, content).digest() != digest:
            raise ValueError(f'{filename}: original IPSW manifest digest mismatch')
        module = im4p_payload(content)
        modules.append(module)
        inputs.append(dict(component=component, path=entry['Info']['Path'],
                           im4p_sha256=hashlib.sha256(content).hexdigest(),
                           module_sha256=hashlib.sha256(module).hexdigest(), entries=len(module_entries(module))))
    bundle = struct.pack('<III', 2, 12, 12 + len(modules[0])) + b''.join(modules)
    check_bundle(bundle)
    trusted = [{entry[:20]: entry[20] for entry in module_entries(module)} for module in modules]
    if not any(path.name == 'dyld_shared_cache_arm64' for path in arguments.cache):
        raise ValueError('Require the actual main cache')
    previous = arguments.previous_bundle.read_bytes() if arguments.previous_bundle else b''
    files = []
    for path in [arguments.launchd, arguments.dyld, *arguments.cache]:
        data = path.read_bytes()
        directories = code_directories(data)
        for directory in directories:
            cdhash = bytes.fromhex(directory['cdhash'])
            matched = [index for index, entries in enumerate(trusted)
                       if entries.get(cdhash) == directory['hash_type']]
            if len(matched) != 1:
                raise ValueError(f'{path}: CodeDirectory not uniquely present in original trust modules')
            directory.update(module_index=matched[0], present_in_previous_bundle=cdhash in previous)
        files.append(dict(path=str(path), sha256=hashlib.sha256(data).hexdigest(), code_directories=directories))
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    if arguments.output.exists():
        raise ValueError('Refusing to overwrite an existing trust bundle')
    arguments.output.write_bytes(bundle)
    report = dict(build='20H392', bundle_sha256=hashlib.sha256(bundle).hexdigest(), bundle_bytes=len(bundle),
                  manifest_sha256=hashlib.sha256(manifest_data).hexdigest(),
                  original_modules_modified=False, own_code_entries_added=False, inputs=inputs, files=files,
                  apple_personalization_claimed=False, hardware_tested=False)
    arguments.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    print(f'Original 20H392 modules: {len(bundle)} bytes, SHA256 {report["bundle_sha256"]}; {len(files)} actual files matched')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--seeds', type=Path, required=True)
    parser.add_argument('--launchd', type=Path, required=True)
    parser.add_argument('--dyld', type=Path, required=True)
    parser.add_argument('--cache', type=Path, action='append', required=True)
    parser.add_argument('--previous-bundle', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    build(parser.parse_args())


if __name__ == '__main__':
    main()
