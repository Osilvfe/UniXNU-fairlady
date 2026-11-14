#!/usr/bin/env python3
"""Build a real signed VerifiedRoot policy bundle for the fairlady root image.

The bundle covers exactly the OS and SystemOS windows recorded in
out/dual_sys/unixnu-root-full.json.  Each policy is signed with the supplied
owner key and carries the APFS volume UUID read from that window.  The output
archive is a kernel link input, not a binary kernel patch.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import struct
import subprocess
import uuid

from fairlady_layout import relocate


class BoundedReader:
    def __init__(self, stream, size):
        self.stream = stream
        self.remaining = size

    def read(self, count=-1):
        if count is None or count < 0:
            count = self.remaining
        count = min(count, self.remaining)
        data = self.stream.read(count) if count else b''
        self.remaining -= len(data)
        return data


def read_exact(stream, offset, size):
    stream.seek(offset)
    data = stream.read(size)
    if len(data) != size:
        raise SystemExit('Short read from the root image')
    return data


def apfs_container_offset(stream, window_offset):
    block = read_exact(stream, window_offset, 4096)
    if block[32:36] == b'NXSB':
        return window_offset
    gpt = read_exact(stream, window_offset + 512, 512)
    if gpt[:8] != b'EFI PART':
        raise SystemExit('Neither NXSB nor a GPT header starts the root window')
    entries_lba = struct.unpack_from('<Q', gpt, 72)[0]
    count = struct.unpack_from('<I', gpt, 80)[0]
    entry_size = struct.unpack_from('<I', gpt, 84)[0]
    if not count or count > 128 or entry_size < 128:
        raise SystemExit('Unexpected GPT entry geometry')
    entries = read_exact(stream, window_offset + entries_lba * 512, count * entry_size)
    starts = []
    for index in range(count):
        entry = entries[index * entry_size:(index + 1) * entry_size]
        if any(entry[:16]):
            starts.append(struct.unpack_from('<Q', entry, 32)[0])
    if len(starts) != 1:
        raise SystemExit('The root window must contain exactly one GPT partition')
    container = window_offset + starts[0] * 512
    if read_exact(stream, container, 36)[32:36] != b'NXSB':
        raise SystemExit('The GPT partition is not an APFS container')
    return container


def btree_lookup(stream, container, block_size, node_oid, wanted):
    node = read_exact(stream, container + node_oid * block_size, block_size)
    flags, level, count = struct.unpack_from('<HHI', node, 0x20)
    table_offset, table_length = struct.unpack_from('<HH', node, 0x28)
    key_base = 0x38 + table_offset + table_length
    root = bool(flags & 1)
    if not flags & 4 or count > 512:
        raise SystemExit('Only a bounded fixed-key APFS B-tree is supported')
    selected = None
    for index in range(count):
        key_offset, value_offset = struct.unpack_from('<HH', node, 0x38 + table_offset + 4 * index)
        key_at = key_base + key_offset
        if key_at + 16 > block_size:
            raise SystemExit('APFS B-tree key is outside its node')
        oid = struct.unpack_from('<Q', node, key_at)[0]
        value_at = block_size - (40 if root else 0) - value_offset
        if value_at < 0 or value_at + (16 if level == 0 else 8) > block_size:
            raise SystemExit('APFS B-tree value is outside its node')
        if oid <= wanted:
            selected = (oid, value_at)
        elif selected:
            break
    if selected is None or selected[0] != wanted:
        raise SystemExit('The APFS object map does not contain the root volume object')
    value_at = selected[1]
    if level:
        child = struct.unpack_from('<Q', node, value_at)[0]
        return btree_lookup(stream, container, block_size, child, wanted)
    return struct.unpack_from('<Q', node, value_at + 8)[0]


def volume_uuid(stream, window_offset):
    container = apfs_container_offset(stream, window_offset)
    nx = read_exact(stream, container, 4096)
    block_size = struct.unpack_from('<I', nx, 36)[0]
    if block_size < 4096 or block_size > 65536 or block_size & (block_size - 1):
        raise SystemExit('Unsupported APFS block size')
    fs_oids = [struct.unpack_from('<Q', nx, 0xb8 + 8 * index)[0] for index in range(6)]
    fs_oids = [oid for oid in fs_oids if oid]
    if len(fs_oids) != 1:
        raise SystemExit('The root container must contain exactly one APFS volume')
    omap_oid = struct.unpack_from('<Q', nx, 0xa0)[0]
    omap = read_exact(stream, container + omap_oid * block_size, block_size)
    tree_oid = struct.unpack_from('<Q', omap, 0x30)[0]
    paddr = btree_lookup(stream, container, block_size, tree_oid, fs_oids[0])
    volume = read_exact(stream, container + paddr * block_size, block_size)
    if volume[32:36] != b'APSB':
        raise SystemExit('The APFS object map did not resolve to a volume superblock')
    return uuid.UUID(bytes=volume[0xf0:0x100]), block_size


def load_manifest_tool(root):
    path = root / 'UniXNU/kits/VerifiedRoot/tools/manifest.py'
    spec = importlib.util.spec_from_file_location('verified_manifest', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def compile_source(record, source, output, includes):
    record = relocate(record)
    arguments = iter(record['arguments'])
    command = []
    found = False
    for value in arguments:
        if value == record['file']:
            command.append(str(source))
            found = True
        elif value == '-o':
            next(arguments)
            command.extend(['-o', str(output)])
        elif value in ('-MF', '-MJ', '-MT', '-MQ'):
            next(arguments)
        elif value not in ('-MD', '-MMD', '-MP'):
            command.append(value)
    if not found or '-o' not in command:
        raise SystemExit('bsd_init compile record lacks its source or output')
    for include in includes:
        command += ['-I', str(include)]
    # The recorded kernel compile line names a libsa export directory that the
    # source-only tree does not populate; it is not an input to these sources.
    command += ['-Wno-error=missing-include-dirs']
    result = subprocess.run(command, cwd=record['directory'], capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(result.stderr[-4000:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument('--tree', type=Path, required=True)
    parser.add_argument('--image', type=Path, required=True)
    parser.add_argument('--windows-json', type=Path, required=True)
    parser.add_argument('--os-uuid', help='Optional expected UUID; the on-disk value must match')
    parser.add_argument('--systemos-uuid', help='Optional expected UUID; the on-disk value must match')
    parser.add_argument('--private-key', type=Path, required=True)
    parser.add_argument('--public-key', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--generation', type=int, default=1)
    parser.add_argument('--expected-image-size', type=int, default=8380219392)
    parser.add_argument('--expected-image-sha256')
    args = parser.parse_args()

    root = args.root.resolve()
    tree = args.tree.resolve()
    image = args.image.resolve()
    output = args.output.resolve()
    windows = json.loads(args.windows_json.read_text())['windows']
    by_name = {window['name']: window for window in windows}
    if set(by_name) != {'OS', 'SystemOS'}:
        raise SystemExit('The root manifest must contain exactly the OS and SystemOS windows')
    if image.stat().st_size != args.expected_image_size:
        raise SystemExit('Refusing an image whose size does not match the recorded fairlady root image')
    if args.expected_image_sha256:
        with image.open('rb') as stream:
            actual_digest = hashlib.file_digest(stream, 'sha256').hexdigest()
        if actual_digest != args.expected_image_sha256:
            raise SystemExit('Root image differs from the explicitly expected SHA256')
    for window in windows:
        if window['offset'] < 0 or window['size'] <= 0 or window['offset'] + window['size'] > image.stat().st_size:
            raise SystemExit('Root window is outside the image: ' + window['name'])
    if not args.private_key.is_file() or not args.public_key.is_file():
        raise SystemExit('An existing owner private/public key pair is required')

    output.mkdir(parents=True, exist_ok=True)
    manifest = load_manifest_tool(root)
    policies = []
    trusted_key_path = None
    trusted_key_data = None
    with image.open('rb') as stream:
        for name, expected in (('OS', args.os_uuid), ('SystemOS', args.systemos_uuid)):
            window = by_name[name]
            actual_uuid, block_size = volume_uuid(stream, window['offset'])
            if expected and str(actual_uuid).upper() != expected.upper():
                raise SystemExit(f'{name} UUID on disk is {actual_uuid}, not {expected}')
            if block_size != 4096:
                raise SystemExit('The verified-block policy currently requires 4096-byte APFS blocks')
            stream.seek(window['offset'])
            policy_dir = output / name.lower()
            record = manifest.make(BoundedReader(stream, window['size']), window['size'],
                                   args.private_key, args.public_key, actual_uuid,
                                   args.generation, policy_dir)
            if record['volume_uuid'] != str(actual_uuid).upper() or record['block_count'] * 4096 < window['size']:
                raise SystemExit('Policy generation did not preserve the signed window identity')
            if record['image_sha256'] != window['sha256']:
                raise SystemExit(f'{name} window hash differs from the recorded image window')
            policy_key_path = policy_dir / 'trusted-key.bin'
            policy_key_data = policy_key_path.read_bytes()
            if (len(policy_key_data) != 395 or not policy_key_data.startswith(b'VROOTKEY') or
                    hashlib.sha256(policy_key_data).hexdigest() != record['trusted_key_sha256']):
                raise SystemExit(f'{name} policy did not produce a valid trusted-key anchor')
            if trusted_key_data is None:
                trusted_key_path = policy_key_path
                trusted_key_data = policy_key_data
            elif policy_key_data != trusted_key_data:
                raise SystemExit('OS and SystemOS policies do not use the same trusted-key anchor')
            policies.append((name, policy_dir / 'manifest.bin', str(actual_uuid).upper()))

    if trusted_key_path is None or trusted_key_data is None:
        raise SystemExit('No trusted-key anchor was generated')

    assembly = output / 'inputs.S'
    text = ['// Generated owner policy bundle: signed original root windows.',
            '.section __DATA_CONST,__const', '.balign 8']
    for name, manifest_path, _ in policies:
        text += [f'.globl _fairlady_{name.lower()}_manifest_start',
                 f'_fairlady_{name.lower()}_manifest_start:',
                 f'.incbin "{manifest_path}"',
                 f'_fairlady_{name.lower()}_manifest_end:']
    text += ['.globl _verified_root_key', '_verified_root_key:',
             f'.incbin "{trusted_key_path.resolve()}"', '.balign 8',
             '.globl _verified_root_policies', '_verified_root_policies:']
    for name, _, _ in policies:
        text += ['  .quad _fairlady_%s_manifest_start' % name.lower(),
                 '  .quad _fairlady_%s_manifest_end - _fairlady_%s_manifest_start' %
                 (name.lower(), name.lower())]
    text += ['.globl _verified_root_policy_count', '_verified_root_policy_count:',
             f'  .quad {len(policies)}']
    assembly.write_text('\n'.join(text) + '\n')

    toolchain = Path(os.environ.get('UNIXNU_TOOLCHAIN', root / 'UniXNU-fairlady/out/linux-toolchain'))
    clang = toolchain / 'llvm' / 'bin' / 'clang-24'
    libtool = toolchain / 'CommandLineTools' / 'usr' / 'bin' / 'libtool'
    if not clang.is_file() or not libtool.is_file():
        raise SystemExit('Toolchain clang or libtool not found under ' + str(toolchain))
    inputs_obj = output / 'inputs.o'
    subprocess.run([str(clang), '-target', 'arm64-apple-ios17.0', '-c',
                    str(assembly), '-o', str(inputs_obj)], check=True)
    record_path = tree / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/bsd/DEVELOPMENT/bsd_init.o.json'
    record = json.loads(record_path.read_text().strip().rstrip(','))
    objects = [inputs_obj]
    for source in (root / 'UniXNU/kits/VerifiedRoot/src/verified_root.c',
                   root / 'UniXNU/kits/VerifiedRoot/adapters/xnu_crypto.c',
                   Path(__file__).resolve().with_name('fairlady-owner-policy-probe.c')):
        obj = output / (source.stem + '.o')
        compile_source(record, source, obj, [root / 'UniXNU/kits/VerifiedRoot/include'])
        objects.append(obj)
    archive = output / 'libVerifiedRootProbe.a'
    archive.unlink(missing_ok=True)
    # cctools ar did not emit a Mach-O symbol table for the large embedded
    # policy object; libtool -static is the supported archive producer here.
    subprocess.run([str(libtool), '-static', '-o', str(archive), *map(str, objects)], check=True)
    report = {
        'image': str(image), 'image_bytes': image.stat().st_size,
        'windows': [{'name': name, 'offset': by_name[name]['offset'], 'size': by_name[name]['size'],
                     'uuid': policy_uuid,
                     'manifest_sha256': hashlib.sha256(path.read_bytes()).hexdigest()}
                    for name, path, policy_uuid in policies],
        'policy_count': len(policies), 'generation': args.generation,
        'private_key_sha256': hashlib.sha256(args.private_key.read_bytes()).hexdigest(),
        'public_key_sha256': hashlib.sha256(args.public_key.read_bytes()).hexdigest(),
        'trusted_key_bytes': len(trusted_key_data),
        'trusted_key_sha256': hashlib.sha256(trusted_key_data).hexdigest(),
        'archive': str(archive), 'archive_sha256': hashlib.sha256(archive.read_bytes()).hexdigest(),
        'boot_root_authenticated': False, 'hardware_tested': False,
        'development_owner_key': True,
    }
    (output / 'policy-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
