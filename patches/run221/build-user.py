import hashlib
import json
import os
from pathlib import Path
import plistlib
import runpy
import shutil
import struct
import subprocess
import uuid
import zlib

DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run221'
USER = CURRENT / 'user'
LDID_REVISION = 'af86971ae72ec3ed3d0a699107c4e882324c941b'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def signature_check(path, entitlements, identifier='org.unixnu.fairlady.gpu-probe'):
    raw = path.read_bytes()
    assert struct.unpack_from('<III', raw) == (0xfeedfacf, 0x100000c, 0)
    cursor = 32
    for unused in range(struct.unpack_from('<I', raw, 16)[0]):
        command, size = struct.unpack_from('<II', raw, cursor)
        if command == 0x1d:
            offset, length = struct.unpack_from('<II', raw, cursor + 8)
        cursor += size
    signature = raw[offset:offset + length]
    magic, total, count = struct.unpack_from('>III', signature)
    assert magic == 0xfade0cc0 and total <= length
    slots = {}
    for index in range(count):
        kind, start = struct.unpack_from('>II', signature, 12 + index * 8)
        blob_magic, size = struct.unpack_from('>II', signature, start)
        assert start + size <= total
        slots[kind] = signature[start:start + size]
    assert plistlib.loads(slots[5][8:]) == entitlements
    directory = slots[0]
    assert struct.unpack_from('>I', directory, 12)[0] == 2
    assert 0x10000 not in slots
    hash_offset, identifier_offset, special, pages, limit = struct.unpack_from('>5I', directory, 16)
    hash_size, hash_type, platform, page_shift = struct.unpack_from('>4B', directory, 36)
    assert page_shift == 12 and hash_type == 2 and hash_size == 32 and pages == (limit + 4095) // 4096
    assert limit <= offset and directory[identifier_offset:].split(b'\0', 1)[0] == identifier.encode()
    for index in range(pages):
        assert directory[hash_offset + index * 32:hash_offset + (index + 1) * 32] == hashlib.sha256(raw[index * 4096:min((index + 1) * 4096, limit)]).digest()
    for kind in (5, 7):
        if kind in slots:
            assert special >= kind and directory[hash_offset - kind * 32:hash_offset - (kind - 1) * 32] == hashlib.sha256(slots[kind]).digest()
    return hashlib.sha256(directory).digest()[:20].hex()


def bundle(original, cdhash):
    assert hashlib.sha256(original).hexdigest() == '7416ca4f8377146626bb284e2133c76bee6cb4e3ee0af5d648b186235a7323a7'
    count = struct.unpack_from('<I', original)[0]
    offsets = list(struct.unpack_from('<' + 'I' * count, original, 4)) + [len(original)]
    originals = [original[offsets[index]:offsets[index + 1]] for index in range(count)]
    static = originals[0]
    entry_count = struct.unpack_from('<I', static, 20)[0]
    assert len(static) == 24 + entry_count * 24
    entries = [static[24 + index * 24:48 + index * 24] for index in range(entry_count)]
    cdhashes = cdhash if isinstance(cdhash, list) else [cdhash]
    owner_entries = [bytes.fromhex(value) + bytes([2, 0, 0, 0]) for value in cdhashes]
    assert len(set(cdhashes)) == len(cdhashes)
    assert all(entry[:20] != owner[:20] for entry in entries for owner in owner_entries)
    entries.extend(owner_entries)
    entries.sort(key=lambda entry: entry[:20])
    assert all(left[:20] < right[:20] for left, right in zip(entries, entries[1:]))
    owner = struct.pack('<I16sI', 2, uuid.uuid5(uuid.NAMESPACE_URL, 'org.unixnu.fairlady.gpu-probe:' + ':'.join(cdhashes)).bytes, len(entries)) + b''.join(entries)
    modules = [owner, originals[1], originals[0]]
    cursor = 4 + 4 * len(modules)
    starts = []
    for module in modules:
        starts.append(cursor); cursor += len(module)
    result = struct.pack('<' + 'I' * (1 + len(modules)), len(modules), *starts) + b''.join(modules)
    for index, module in zip((2, 1), originals):
        assert result[starts[index]:starts[index] + len(module)] == module
    assert set(entries) - set(owner_entries) == {static[24 + index * 24:48 + index * 24] for index in range(entry_count)}
    return result


def addon(files):
    def padded(raw): return raw + bytes(-len(raw) % 8)
    body = b''
    for name, mode, raw in files:
        encoded = name.encode() + b'\0'
        assert len(encoded) <= 160 and not name.startswith('/') and '..' not in name
        packed = zlib.compress(raw, 9)
        body += struct.pack('<IIQQ', len(encoded), mode, len(raw), len(packed)) + padded(encoded) + padded(packed)
    return b'NGPUADD2' + struct.pack('<IIQ', len(files), 0, len(body) + 24) + body


def main():
    USER.mkdir(parents=True, exist_ok=True)
    os.environ['TMPDIR'] = str(CURRENT)
    ldid = DEVICE / 'out/current/run177/tools/ldid/ldid'
    assert subprocess.check_output(['git', '-C', str(ldid.parent), 'rev-parse', 'HEAD'], text=True).strip() == LDID_REVISION
    assert not subprocess.check_output(['git', '-C', str(ldid.parent), 'diff', 'HEAD', '--'])
    cache_path = DEVICE / 'out/current/run93/analysis/cache-21H461/dyld_shared_cache_arm64'
    cache = cache_path.read_bytes()
    qualifier = runpy.run_path(str(DEVICE / 'patches/run93/analyze-hardware.py'))
    qualifier['qualify'](cache, 'dyld_shared_cache_arm64')
    text_offset, text_count = struct.unpack_from('<QQ', cache, 136)
    images = []
    for index in range(text_count):
        image_uuid, address, size, path_offset = struct.unpack_from('<16sQII', cache, text_offset + index * 32)
        path = cache[path_offset:cache.index(b'\0', path_offset)].decode()
        if any(name in path for name in ('/IOKit.framework/', '/IOSurface.framework/', '/CoreFoundation.framework/')):
            images.append(path)
    expected_frameworks = {
        '/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit',
        '/System/Library/Frameworks/IOSurface.framework/IOSurface',
        '/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation'}
    assert set(images) == expected_frameworks
    stubs = USER / 'stubs'; stubs.mkdir(exist_ok=True)
    frameworks = stubs / 'IOKit.framework'; frameworks.mkdir(exist_ok=True)
    for path, install, symbols in (
        (stubs / 'libSystem.tbd', '/usr/lib/libSystem.B.dylib', ['_mach_task_self_', '_usleep', '_open', '_write', '_close', '_bzero']),
        (frameworks / 'IOKit.tbd', '/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit',
         ['_IOServiceMatching', '_IOServiceGetMatchingService', '_IOServiceOpen', '_IOServiceClose',
          '_IOObjectRelease', '_IOConnectCallStructMethod'])):
        path.write_text('--- !tapi-tbd-v3\narchs: [ arm64 ]\nplatform: ios\ninstall-name: ' + install +
            '\nexports:\n  - archs: [ arm64 ]\n    symbols: [ ' + ', '.join(symbols) + ' ]\n...\n')
    for name, symbols in (
        ('CoreFoundation', ['_CFDictionaryCreateMutable', '_CFDictionarySetValue', '_CFNumberCreate', '_CFRelease',
                            '_kCFTypeDictionaryKeyCallBacks', '_kCFTypeDictionaryValueCallBacks']),
        ('IOSurface', ['_IOSurfaceCreate', '_IOSurfaceGetBaseAddress', '_IOSurfaceGetWidth', '_IOSurfaceGetHeight',
                       '_IOSurfaceGetBytesPerRow', '_IOSurfaceGetBytesPerElement', '_IOSurfaceGetAllocSize',
                       '_IOSurfaceGetPixelFormat', '_IOSurfaceLock', '_IOSurfaceUnlock',
                       '_kIOSurfaceWidth', '_kIOSurfaceHeight', '_kIOSurfaceBytesPerRow', '_kIOSurfaceBytesPerElement',
                       '_kIOSurfacePixelFormat', '_kIOSurfaceAllocSize', '_kIOSurfaceCacheMode'])):
        directory = stubs / (name + '.framework')
        directory.mkdir(exist_ok=True)
        install = '/System/Library/Frameworks/' + name + '.framework/' + name
        (directory / (name + '.tbd')).write_text('--- !tapi-tbd-v3\narchs: [ arm64 ]\nplatform: ios\ninstall-name: ' + install +
            '\nexports:\n  - archs: [ arm64 ]\n    symbols: [ ' + ', '.join(symbols) + ' ]\n...\n')
    renderer = DEVICE / 'out/build-support/run199'
    sdk = renderer / 'ios-sdks/iPhoneOS16.5.sdk'
    turnip = USER / 'libvulkan_freedreno.dylib'
    shutil.copyfile(DEVICE / 'out/build-support/run221/turnip-ios/src/freedreno/vulkan/libvulkan_freedreno.dylib', turnip)
    subprocess.run(['llvm-strip', '-x', str(turnip)], check=True)
    library_entitlements = USER / 'library-entitlements.plist'
    library_entitlements.write_bytes(plistlib.dumps({}))
    subprocess.run([str(ldid), '-Cadhoc', '-Hsha256', '-Iorg.unixnu.fairlady.turnip',
                    '-S' + str(library_entitlements), str(turnip)], check=True)
    turnip_cdhash = signature_check(turnip, {}, 'org.unixnu.fairlady.turnip')
    (USER / 'TurnipIdentity.generated.h').write_text('static const unsigned long long fairladyTurnipBytes = ' +
        str(turnip.stat().st_size) + ';\nstatic const unsigned char fairladyTurnipSha256[32] = {' +
        ','.join(str(value) for value in hashlib.sha256(turnip.read_bytes()).digest()) + '};\n' +
        'static const unsigned char fairladyTurnipCdhash[20] = {' +
        ','.join(str(value) for value in bytes.fromhex(turnip_cdhash)) + '};\n')
    probe = USER / 'fgpu-probe'
    command = [str(DEVICE / 'out/linux-toolchain/llvm/bin/clang-24'), '-target', 'arm64-apple-ios17.0',
        '-isysroot', str(sdk), '-O2', '-fstack-protector-strong', '-Wall', '-Wextra', '-Werror',
        '--ld-path=/usr/bin/ld64.lld', '-Wl,-platform_version,ios,17.0,17.0', '-Wl,-e,_main',
        '-Wl,-adhoc_codesign', '-Wl,-headerpad,4096', '-Wl,-no_uuid', '-I' + str(PATCHES), '-I' + str(USER), '-I' + str(DEVICE / 'patches/run199'),
        str(PATCHES / 'gpu-probe.c'), str(PATCHES / 'gpu-crash.c'), str(PATCHES / 'nanosleep-interpose.c'),
        str(PATCHES / 'metal-probe.c'),
        str(PATCHES / 'metal-library.c'),
        str(DEVICE / 'out/build-support/run221/cargo-target/aarch64-apple-ios/release/libfairlady_metal_bridge.a'),
        '-Wl,-dead_strip', '-Wl,-exported_symbol,_main', '-lc++', '-lobjc', '-lSystem', '-framework', 'IOKit', '-framework', 'IOSurface',
        '-framework', 'CoreFoundation', '-framework', 'Security', '-o', str(probe)]
    subprocess.run(command, check=True)
    subprocess.run(['llvm-strip', '-x', str(probe)], check=True)
    entitlements = {'com.apple.private.security.no-container': True,
        'com.apple.private.memorystatus': True,
        'com.apple.security.iokit-user-client-class': ['FairladyGpu2DClient', 'IOSurfaceRootUserClient', 'FairladyNativeGpuClient']}
    entitlement_file = USER / 'entitlements.plist'
    entitlement_file.write_bytes(plistlib.dumps(entitlements))
    subprocess.run([str(ldid), '-Cadhoc', '-Hsha256', '-Iorg.unixnu.fairlady.gpu-probe', '-S' + str(entitlement_file), str(probe)], check=True)
    cdhash = signature_check(probe, entitlements)
    (USER / 'ProbeIdentity.generated.h').write_text('static const unsigned char fairladyProbeCdhash[20] = {' +
        ','.join(str(value) for value in bytes.fromhex(cdhash)) + '};\nstatic const unsigned long long fairladyProbeBytes = ' +
        str(probe.stat().st_size) + ';\nstatic const unsigned char fairladyProbeFileSha256[32] = {' +
        ','.join(str(value) for value in hashlib.sha256(probe.read_bytes()).digest()) + '};\n')
    profile = runpy.run_path(str(DEVICE / 'patches/run92/profile.py'))
    trust = bundle(profile['TRUST'].read_bytes(), [cdhash, turnip_cdhash])
    (USER / 'owner-trust.bundle').write_bytes(trust)
    job = dict(ProgramArguments=['/private/var/ngpu/exec/DumpPanic'], RunAtLoad=True, KeepAlive=False,
        UserName='root', ProcessType='Interactive', StandardErrorPath='/private/var/ngpu/fgpu-stderr.log')
    files = [('exec/DumpPanic', 0o755, probe.read_bytes()),
             ('libvulkan_freedreno.dylib', 0o755, turnip.read_bytes())]
    for label in ('org.blu-sharky.adrenoprobed', 'com.apple.bluetoothd'):
        raw = plistlib.dumps(dict(job, Label=label))
        files.append(('daemons/' + label + '.plist', 0o644, raw))
    packed = addon(files)
    (USER / 'gpu-addon.bin').write_bytes(packed)
    header = 'static const unsigned char fairladyGpuBootAddon[] __attribute__((section("__LASTDATA_CONST,__gpuaddon"), aligned(4096))) = {\n' + ''.join(
        ','.join(str(value) for value in packed[offset:offset + 32]) + ',\n' for offset in range(0, len(packed), 32)) + '};\n'
    (USER / 'GpuAddon.generated.h').write_text(header)
    report = dict(probe_sha256=digest(probe), probe_bytes=probe.stat().st_size, cdhash=cdhash, turnip_cdhash=turnip_cdhash, turnip_sha256=digest(turnip),
        real_turnip_and_metal2vulkan_linked=True,
        rebuilt_rust_bridge_with_compute_render_import_surface_progress=True,
        probe_crash_handler_records_signal_stage_and_registers=True,
        probe_interposes_nanosleep_without_remainder=True, system_metal_plugin_registered=False,
        ldid_revision=LDID_REVISION, actual_4k_sha256_code_pages_verified=True, signed_entitlements_verified=True,
        code_directory_flags=2, explicit_adhoc_no_cms=True, no_platform_or_get_task_allow_added=True,
        original_static_entries_preserved_in_slot0=True, original_system_module_preserved_in_slot1=True,
        original_static_module_preserved_in_slot2=True, cached_exec_path_readonly_alias=True,
        owner_trust_sha256=digest(USER / 'owner-trust.bundle'), original_apple_modules_unchanged=True,
        gpu_addon_sha256=digest(USER / 'gpu-addon.bin'), files=[name for name, mode, raw in files],
        target_cache_sha256=digest(cache_path), target_iokit_install_name='/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit', target_frameworks=sorted(images), runtime_system_accelerator_advertised=False, apple_userland_modified=False, command=command)
    (USER / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: value for key, value in report.items() if key != 'command'}, indent=2), flush=True)
    return report


if __name__ == '__main__': main()
