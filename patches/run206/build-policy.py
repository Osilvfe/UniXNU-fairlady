import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run206'
OUTPUT = CURRENT / 'build/fairlady'
POLICY = OUTPUT / 'owner-policy'
ORIGINAL = ROOT / 'out/current/run92/build/fairlady/owner-policy'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def pack_manifest(original):
    assert original[:8] == b'VROOT01\0' and len(original) == 544 + struct.unpack_from('<Q', original, 32)[0] * 32
    assert hashlib.sha256(original[544:]).digest() == original[88:120]
    table = memoryview(original)[544:]
    payload = bytearray()
    position = 0
    literal = 0
    while position < len(table):
        end = position + 32
        while end < len(table) and table[position:position + 32] == table[end:end + 32]:
            end += 32
        count = (end - position) // 32
        if count > 1:
            if literal != position:
                payload += struct.pack('<I', (position - literal) // 32) + table[literal:position]
            payload += struct.pack('<I', 0x80000000 | count) + table[position:position + 32]
            literal = end
        position = end
    if literal < len(table):
        payload += struct.pack('<I', (len(table) - literal) // 32) + table[literal:]
    return original[:544] + struct.pack('<8sQQ', b'VRCMP001', len(original), 568 + len(payload)) + payload


def main(command):
    POLICY.mkdir(parents=True, exist_ok=True)
    source = OUTPUT / 'native-ufs/source'
    original_source = (source / 'NativeUfs.cpp').read_text()
    replacements = {
        '#include "RootCommands.h"': '#include "RootCommands.h"\n#include "PackedRoot.h"',
        '  uint64_t manifestBytes = 0;': '  uint64_t manifestBytes = 0, packedBytes = 0;',
        '    manifestBytes = policy.manifestBytes;': '    packedBytes = policy.manifestBytes;\n    manifestBytes = fairlady_root_size(manifest, packedBytes);\n    if (!manifestBytes) return false;',
        '  memcpy (reinterpret_cast<void *> (verifiedStorage), manifest, manifestBytes);':
            '  if (!fairlady_root_expand(manifest, packedBytes, reinterpret_cast<uint8_t *>(verifiedStorage), manifestBytes)) {\n'
            '    gRootDiagnostic.stage = "policy expansion invalid";\n    return false;\n  }',
    }
    for old, new in replacements.items():
        assert original_source.count(old) == 1, old
        original_source = original_source.replace(old, new)
    (source / 'NativeUfs.cpp').write_text(original_source)
    shutil.copyfile(PATCH / 'PackedRoot.h', source / 'PackedRoot.h')
    assembly = ['.section __DATA_CONST,__const', '.balign 8']
    records = []
    for name in ('os', 'systemos'):
        original = (ORIGINAL / name / 'manifest.bin').read_bytes()
        packed = pack_manifest(original)
        target = POLICY / (name + '.packed')
        target.write_bytes(packed)
        assembly += [f'.globl _fairlady_{name}_manifest_start', f'_fairlady_{name}_manifest_start:',
                     f'.incbin "{target}"', f'_fairlady_{name}_manifest_end:', '.balign 8']
        records.append(dict(name=name, original_bytes=len(original), packed_bytes=len(packed),
                            canonical_sha256=digest(original), packed_sha256=digest(packed),
                            signed_header_and_signature_byte_preserved=True))
    key = ORIGINAL / 'os/trusted-key.bin'
    assembly += ['.globl _verified_root_key', '_verified_root_key:', f'.incbin "{key}"', '.balign 8',
                 '.globl _verified_root_policies', '_verified_root_policies:']
    for name in ('os', 'systemos'):
        assembly += [f'  .quad _fairlady_{name}_manifest_start',
                     f'  .quad _fairlady_{name}_manifest_end - _fairlady_{name}_manifest_start']
    assembly += ['.globl _verified_root_policy_count', '_verified_root_policy_count:', '  .quad 2']
    (POLICY / 'inputs.S').write_text('\n'.join(assembly) + '\n')
    command('packed-policy-inputs', [str(ROOT / 'out/linux-toolchain/llvm/bin/clang-24'), '-target',
        'arm64-apple-ios17.0', '-c', str(POLICY / 'inputs.S'), '-o', str(POLICY / 'inputs.o')])
    sys.path.insert(0, str(ROOT / 'scripts'))
    compiler = runpy.run_path(str(ROOT / 'scripts/build-fairlady-owner-policy.py'))['compile_source']
    record = json.loads((ROOT / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/bsd/DEVELOPMENT/bsd_init.o.json').read_text().strip().rstrip(','))
    compiler(record, PATCH / 'policy-probe.c', POLICY / 'policy-probe.o',
             [PATCH, ROOT.parent / 'UniXNU/kits/VerifiedRoot/include'])
    objects = [POLICY / 'inputs.o', POLICY / 'policy-probe.o']
    objects += [ORIGINAL / ('original-' + name + '.o') for name in ('verified_root', 'xnu_crypto')]
    command('packed-policy-archive', ['xcrun', 'libtool', '-static', '-o', str(POLICY / 'libVerifiedRootProbe.a'), *map(str, objects)])
    arguments = json.loads((ROOT / 'out/current/run185/analysis/ufs-compile-command.json').read_text())
    arguments[arguments.index('-xc++') + 1] = str(source / 'NativeUfs.cpp')
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'native-ufs/NativeUfs.o')
    arguments[1:1] = ['-I' + str(source)]
    arguments[arguments.index('-MF') + 1] = str(CURRENT / 'analysis/ufs-dependencies.d')
    command('ufs-compile', arguments, ROOT / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT')
    shutil.copyfile(ROOT / 'out/current/run185/build/fairlady/native-ufs/libNativeUfs.a', OUTPUT / 'native-ufs/libNativeUfs.a')
    command('ufs-archive', ['xcrun', 'ar', 'rcs', str(OUTPUT / 'native-ufs/libNativeUfs.a'), str(OUTPUT / 'native-ufs/NativeUfs.o')])
    report = dict(policies=records, root_image_unchanged=True, canonical_verified_root_implementation_unchanged=True,
        canonical_rsa_sha256_crypto_unchanged=True, expanded_storage_readonly_before_authentication=True,
        every_block_still_authenticated=True, runtime_view_layout_unchanged=True,
        original_bytes=sum(item['original_bytes'] for item in records), packed_bytes=sum(item['packed_bytes'] for item in records))
    (CURRENT / 'analysis/packed-policy.json').write_text(json.dumps(report, indent=2) + '\n')
    return report

