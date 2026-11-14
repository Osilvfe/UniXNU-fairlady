#!/usr/bin/env python3
"""Build the upstream GOP backend against the exact original display ABI."""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / 'build/native-legacy-display'
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from native_prelink import macho, backed_offset, exports


def require(value, message):
    if not value:
        raise SystemExit(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(command, **kwargs):
    return subprocess.check_output([str(value) for value in command], **kwargs)


def object_symbols(raw, metadata):
    command = next(offset for kind, offset, _ in metadata['commands'] if kind == 2)
    symbols, count, strings, _ = struct.unpack_from('<4I', raw, command + 8)
    result = []
    for index in range(count):
        name, kind, _, _, address = struct.unpack_from('<IBBHQ', raw, symbols + index * 16)
        start = strings + name
        result.append((raw[start:raw.index(0, start)].decode(), address, kind))
    return result


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    reference = Path(os.environ['XNU_DISPLAY_REFERENCE'])
    raw = reference.read_bytes()
    metadata = macho(raw)
    plan = json.loads(reference.with_suffix('.json').read_text())
    require(digest(reference) == plan['candidate_sha256'], 'Display reference hash mismatch')
    require(plan['original_executable_sha256']['com.apple.iokit.IOMobileGraphicsFamily'] ==
            '2e044ee68c1650397e1435234ca6459206262e4c7ed709cb7131c6f664f9bd9b',
            'Unqualified MobileGraphics executable')

    def read(address, size):
        offset = backed_offset(metadata['segments'], address, size, len(raw))
        return raw[offset:offset + size]

    for family in ('com.apple.iokit.IOMobileGraphicsFamily', 'com.apple.iokit.IOSurface'):
        extent = next(entry for entry in plan['extents']
                      if entry['module'] == family and entry['segment'] == '__TEXT_EXEC')
        require(hashlib.sha256(read(extent['va'], extent['size'])).hexdigest() ==
                plan['original_executable_sha256'][family], 'Original executable changed: ' + family)
    names = {name: address for address, group in exports(raw, metadata).items() for name in group}

    def vptr(address):
        first, second, third = struct.unpack('<3I', read(address, 12))
        require(first & 0x9f00001f == 0x90000008 and second & 0xffc003ff == 0x91000108 and
                third == 0x91004108, 'Original constructor vptr shape changed')
        immediate = ((first >> 5) & 0x7ffff) * 4 + ((first >> 29) & 3)
        if immediate & (1 << 20):
            immediate -= 1 << 21
        return (address & ~4095) + (immediate << 12) + ((second >> 10) & 4095) + 16

    def branch(address):
        instruction, = struct.unpack('<I', read(address, 4))
        require(instruction & 0xfc000000 == 0x94000000, 'Expected original direct call')
        immediate = instruction & 0x3ffffff
        return address + 4 * (immediate - (1 << 26) if immediate & (1 << 25) else immediate)

    base_pointer = vptr(0xfffffff00577b324)
    service_pointer = vptr(0xfffffff00577b51c)
    legacy_pointer = vptr(0xfffffff0057865d8)
    base = struct.unpack('<262Q', read(base_pointer, 262 * 8))
    service = struct.unpack('<262Q', read(service_pointer, 262 * 8))
    legacy = struct.unpack('<358Q', read(legacy_pointer, 358 * 8))
    require(branch(0xfffffff0057865fc) == 0xfffffff00577b510 and
            branch(0xfffffff00577b540) == 0xfffffff00577b318 and
            branch(0xfffffff005786630) == 0xfffffff00577b55c, 'Original constructor ancestry mismatch')
    require([index for index, pair in enumerate(zip(base, service)) if pair[0] != pair[1]] == [0, 1, 7],
            'Service operation layout changed')
    require(all(legacy) and read(legacy_pointer + 358 * 8, 24) == bytes(24), 'Legacy vtable extent changed')
    pure = [index for index, address in enumerate(legacy) if address == names['___cxa_pure_virtual']]
    require(pure == [211, 213, 245, 246, 306, 307, 337, 338, 345], 'Legacy abstract slots changed')
    require(base[141] == names['__ZN9IOService13newUserClientEP4taskPvjPP12IOUserClient'],
            'newUserClient ABI mismatch')

    header = (ROOT / 'drivers/Display/LegacyABI.template.h').read_text()
    declarations = {
        184: 'bool isMainDisplay()', 188: 'IOReturn getDotPitch(uint32_t *)',
        213: 'IOReturn supportedFrameInfo(uint32_t,uint32_t *,char *,uint32_t *)=0',
        249: 'void getDisplayDimensions(uint32_t *,uint32_t *)', 288: 'bool startHardware()',
        290: 'void kickSwapQueue()', 295: 'void completeCurrentSwap()',
        296: 'bool validateSwap(const OriginalLegacySwapRequest *)',
        301: 'bool getRefreshAttributes(uint64_t *,bool)',
        337: 'IOReturn collectCompletionReports(uint32_t,void *,uint32_t *,uint32_t)=0',
    }
    for slot in range(168, 358):
        if slot in declarations:
            declaration = declarations[slot]
        elif slot in pure:
            declaration = f'__attribute__((noreturn)) void opaque{slot}()=0'
        else:
            declaration = f'__attribute__((deprecated("Unclassified ABI"))) void opaque{slot}()'
        header += ' virtual ' + declaration + ';\n'
    header += '};\nstatic_assert(sizeof(IOMobileFramebufferLegacy)==0x18a0);\n'
    (OUTPUT / 'OriginalLegacyFramebufferABI.h').write_text(header)
    print(run(['python3', ROOT / 'scripts/build-arm-driver.py', 'NativeLegacyDisplay'], text=True), end='')
    object_path = OUTPUT / 'NativeLegacyDisplay.o'
    object_raw = object_path.read_bytes()
    object_metadata = macho(object_raw)
    symbols = object_symbols(object_raw, object_metadata)
    table = next(address for name, address, _ in symbols if name == '__ZTV19NativeLegacyDisplay')
    relocations = {}
    for segment in object_metadata['segments']:
        for section in segment['sections']:
            if section['va'] <= table < section['va'] + section['size']:
                offset, count = struct.unpack_from('<2I', object_raw, section['command_offset'] + 56)
                for index in range(count):
                    site, bits = struct.unpack_from('<2I', object_raw, offset + index * 8)
                    if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                        relocations[section['va'] + site] = symbols[bits & 0xffffff][0]
    compiled = [relocations.get(table + 16 + slot * 8) for slot in range(358)]
    require(all(compiled) and table + 16 + 358 * 8 not in relocations, 'Compiled vtable extent mismatch')
    bindings = {
        '__ZN25IOMobileFramebufferLegacyC2EPK11OSMetaClass': 0xfffffff0057865cc,
        '__ZN25IOMobileFramebufferLegacyD2Ev': 0xfffffff005786618,
        '__ZN25IOMobileFramebufferLegacy10gMetaClassE': 0xfffffff006b35940,
        '__ZTV25IOMobileFramebufferLegacy': legacy_pointer - 16,
    }
    owned = []
    for slot, name in enumerate(compiled):
        if name.startswith(('__ZN19NativeLegacyDisplay', '__ZNK19NativeLegacyDisplay')):
            owned.append(slot)
        elif '25IOMobileFramebufferLegacy' in name:
            require(slot not in pure, 'Original abstract target imported')
            bindings[name] = legacy[slot]
        else:
            require(slot < 168 and names.get(name) == legacy[slot], 'Native inherited slot mismatch')
    require(owned == sorted([0, 1, 7, 14, 84, 86, 87, 141, 155, 184, 188, 288, 290, 296, 301] + pure),
            'Upstream owned method set changed')
    undefined = {name for name, _, kind in symbols if kind == 1 and 'IOMobileFramebufferLegacy' in name}
    require(undefined == set(bindings), 'Original class imports mismatch')
    for name, address, field, wide in (
            ('descriptor', 0xfffffff004b9ead0, 48, True), ('width', 0xfffffff004b9ebbc, 88, True),
            ('height', 0xfffffff004b9ebc4, 96, True), ('stride', 0xfffffff004b9ebd4, 104, True),
            ('allocation', 0xfffffff004b9ebfc, 144, True), ('format', 0xfffffff004b9ebac, 128, False),
            ('planes', 0xfffffff004b9ebf4, 152, False)):
        expected = (0xf9400000 if wide else 0xb9400000) | ((field // (8 if wide else 4)) << 10)
        require(read(address, 8) == struct.pack('<2I', expected, 0xd65f03c0), 'IOSurface getter mismatch: ' + name)
        bindings['_native_legacy_surface_' + name] = address
    checks = {
        0xfffffff005796720: 'ff0302d1fd7b07a9fdc30191a0831ff8',
        0xfffffff005796830: '08ed4af9', 0xfffffff00579685c: 'e2230091c3008052240080521684ff97',
        0xfffffff005795fbc: '0ab182d2', 0xfffffff00579ea68: '888888d28888a0f2',
        0xfffffff00579ec54: '08b544f9', 0xfffffff005787ef8: '080040f9088144f900013fd6e0000037',
        0xfffffff005795b98: 'e00740f9280080520101001272d3ff97',
        0xfffffff00578aa7c: '080040f9084545f9030080d2e20303aa0400805200013fd6',
        0xfffffff005777e9c: '080040f908e142f900013fd6c0000036',
    }
    for address, expected in checks.items():
        require(read(address, len(expected) // 2).hex() == expected, f'Original ABI callsite mismatch: {address:#x}')
    require(legacy[301] == 0xfffffff00579ea5c and legacy[295] == 0xfffffff005795b88,
            'Refresh/completion dispatch mismatch')
    getter = legacy[249]
    for offset, field in ((0x30, 5808), (0x58, 5812)):
        require(struct.unpack('<I', read(getter + offset, 4))[0] ==
                0xb9400000 | ((field // 4) << 10) | (8 << 5) | 8, 'Display dimensions layout mismatch')
    require(read(0xfffffff00579ebb8, 16).hex() == 'ff0302d1fd7b07a9fdc30191a0031ff8' and
            read(0xfffffff00579ed54, 16).hex() == '086540f90173ff90218c0c9100013fd6',
            'Refresh publisher mismatch')
    bindings['_native_legacy_vsync_notify'] = 0xfffffff005796720
    bindings['_native_legacy_set_refresh_properties'] = 0xfffffff00579ebb8
    assembly = OUTPUT / 'original-bindings.S'
    assembly.write_text(''.join(f'.globl {name}\n.set {name}, {address:#x}\n'
                                for name, address in sorted(bindings.items())))
    run(['xcrun', 'clang', '-target', 'arm64-apple-ios17.0', '-c', assembly,
         '-o', OUTPUT / 'original-bindings.o'])
    late = OUTPUT / 'NativeLegacyDisplay.late.o'
    run(['/usr/bin/llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
         '--globalize-symbol=__GLOBAL__sub_I_NativeLegacyDisplay.cpp', object_path, late])

    def code(blob):
        section = next(section for segment in macho(blob)['segments'] for section in segment['sections']
                       if section['name'] == '__text')
        return blob[section['fileoff']:section['fileoff'] + section['size']]

    require(code(object_raw) == code(late.read_bytes()), 'Owned code changed while staging late initializer')
    record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json')
                        .read_text().strip().rstrip(','))
    source = ROOT / 'drivers/Display/FairladyDisplay.cpp'
    command = []
    arguments = record['arguments']
    index = 0
    while index < len(arguments):
        argument = arguments[index]
        if argument == record['file']:
            command.append(str(source))
        elif argument == '-o':
            command.extend(['-o', str(OUTPUT / 'FairladyDisplay.o')])
            index += 1
        elif argument == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not argument.startswith('-W'):
            command.append(argument)
        index += 1
    command += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unnecessary-virtual-specifier',
                '-Wno-c99-designator', '-Wno-reorder-init-list', '-Wno-deprecated-enum-enum-conversion',
                '-I', str(ROOT / '.cache/xnu-work/osfmk')]
    trace = os.environ.get('XNU_NATIVE_LEGACY_TRACE', '0')
    require(trace in ('0', '1'), 'Invalid Legacy trace build mode')
    command += ['-DXNU_NATIVE_LEGACY_TRACE=' + trace]
    (OUTPUT / 'fairlady-compile-command.json').write_text(json.dumps(command, indent=2) + '\n')
    run(command, cwd=record['directory'])
    process_record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/startup.o.json')
                                .read_text().strip().rstrip(','))
    process_command = []
    arguments = process_record['arguments']
    index = 0
    while index < len(arguments):
        argument = arguments[index]
        if argument == process_record['file']:
            process_command.append(str(ROOT / 'drivers/Display/UiProcessProbe.c'))
        elif argument in ('-o', '-MF', '-MT', '-MJ'):
            if argument == '-o': process_command.extend(['-o', str(OUTPUT / 'UiProcessProbe.o')])
            index += 1
        elif argument == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not argument.startswith('-W'):
            process_command.append(argument)
        index += 1
    process_command += ['-Wall', '-Wextra', '-Werror', '-mgeneral-regs-only',
                        '-I', str(ROOT / '.cache/xnu-work/osfmk')]
    (OUTPUT / 'ui-compile-command.json').write_text(json.dumps(process_command, indent=2) + '\n')
    run(process_command, cwd=process_record['directory'])
    archive = OUTPUT / 'libNativeLegacyDisplay.late.a'
    archive.unlink(missing_ok=True)
    archive_objects = [late, OUTPUT / 'original-bindings.o', OUTPUT / 'FairladyDisplay.o']
    if trace == '1': archive_objects.append(OUTPUT / 'UiProcessProbe.o')
    run(['xcrun', 'ar', 'rcs', archive, *archive_objects])
    sources = [ROOT / name for name in ('drivers/Display/LegacyABI.template.h', 'drivers/Display/DisplayTrace.h',
               'drivers/Display/FairladyDisplay.cpp', 'drivers/Display/UiProcessProbe.c', 'drivers/GopFramebuffer/NativeLegacyDisplay.cpp',
               'drivers/GopFramebuffer/NativeLegacyRequest.h', 'scripts/build-fairlady-display.py')]
    report = {
        'archive_sha256': digest(archive), 'source_sha256': {str(path.relative_to(ROOT)): digest(path) for path in sources},
        'reference_sha256': digest(reference), 'original_sha256': plan['original_sha256'],
        'original_family_text_sha256': plan['original_executable_sha256']['com.apple.iokit.IOMobileGraphicsFamily'],
        'bindings': {name: hex(address) for name, address in bindings.items()},
        'virtual_entries': 358, 'owned_entries': owned, 'abstract_slots': pure,
        'generated_abi_sha256': digest(OUTPUT / 'OriginalLegacyFramebufferABI.h'),
        'runtime_metadata_checked_before_allocation': True, 'original_instructions_modified': False,
        'gpu_acceleration_enabled': False, 'hardware_tested': False,
        'client_trace_enabled': trace == '1', 'ui_worker_enabled': trace == '1',
    }
    (OUTPUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: exact original display ABI, upstream GOP backend and fairlady CPU scanout archive')


if __name__ == '__main__':
    main()
