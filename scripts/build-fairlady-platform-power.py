#!/usr/bin/env python3
"""Build the guarded upstream PMGR provider against an audited prelink ABI."""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/sheng-platform-power'
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT / 'kits/XnuPrelink'))
from native_prelink import macho, backed_offset, exports

UPSTREAM_REVISION = '1cab151541ee3d7ee2905b7e073b1c754d2d0d66'
UPSTREAM_SOURCE_SHA256 = 'cf9abdfff931390a6d72162d92ba1c32544cde989cfecfabe06e2ee7a809efce'


def run(command, **kwargs):
    return subprocess.check_output([str(value) for value in command], timeout=90, **kwargs)


def require(value, message):
    if not value:
        raise SystemExit(message)


def reference_candidate():
    explicit = os.environ.get('XNU_PMGR_REFERENCE')
    candidates = [Path(explicit)] if explicit else []
    candidates += [ROOT / 'build/xnu-prelink/native-owner-ufs-rootauth3-candidate.macho']
    candidates += sorted((ROOT / 'build/xnu-prelink').glob(
        'native-owner-ufs-cpu-desktop-*-candidate.macho'), key=lambda path: path.stat().st_mtime,
        reverse=True)
    reference = next((path.resolve() for path in candidates if path.is_file()), None)
    require(reference is not None,
            'No audited PMGR reference candidate; set XNU_PMGR_REFERENCE to a candidate with its JSON report')
    require(reference.with_suffix('.json').is_file(),
            f'PMGR reference report missing: {reference.with_suffix(".json")}')
    return reference


reference = reference_candidate()
original = Path(os.environ.get(
    'XNU_PMGR_ORIGINAL',
    ROOT / '.cache/firmware/kernelcache.macho/kernelcache.release.ipad7.decompressed')).resolve()
require(original.is_file(),
        'Original kernelcache missing; set XNU_PMGR_ORIGINAL to the decompressed target kernelcache')
print(run(['python3', ROOT / 'scripts/audit-amfi-pmgr-contract.py',
           '--candidate', reference, '--original', original], text=True), end='')
header = '''// Generated exact storage/slot ABI; private fields stay opaque.
#pragma once
#include <IOKit/IOPMGR.h>
class ApplePMGR : public IOPMGR {
 OSDeclareAbstractStructors(ApplePMGR)
 unsigned char originalPrivate[0x4b8a8-sizeof(IOPMGR)];
public:
'''
guards = ''
for slot in range(177, 340):
    if slot == 320:
        header += ' virtual uint32_t readAon();\n'
    elif slot == 321:
        header += ' virtual void writeAon(uint64_t);\n'
    else:
        header += f' virtual void opaque{slot}() = 0;\n'
        guards += f' void opaque{slot}() override {{ unavailable({slot}); }}\n'
header += '};\nstatic_assert(sizeof(ApplePMGR)==0x4b8a8,"Original provider storage");\n'
(OUT / 'OriginalPMGRABI.h').write_text(header)
(OUT / 'GuardedPMGRSlots.inc').write_text(guards)
source = ROOT / 'kits/fairlady/ShengPlatformPower.cpp'
source_digest = hashlib.sha256(source.read_bytes()).hexdigest()
require(source_digest == UPSTREAM_SOURCE_SHA256, 'ShengPlatformPower.cpp differs from its pinned upstream source')
obj = OUT / 'ShengPlatformPower.o'
record = json.loads((ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json').read_text().strip().rstrip(','))
command = []
index = 0
arguments = record['arguments']
while index < len(arguments):
    argument = arguments[index]
    if argument == record['file']:
        command.append(source)
    elif argument == '-o':
        command += ['-o', obj]
        index += 1
    elif argument == '-Xclang' and arguments[index + 1].startswith('-W'):
        index += 1
    elif not argument.startswith('-W'):
        command.append(argument)
    index += 1
command += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-c99-designator',
            '-Wno-reorder-init-list', '-Wno-deprecated-enum-enum-conversion',
            '-Wno-unnecessary-virtual-specifier', '-I', OUT, '-I', ROOT / '.cache/xnu-work/osfmk']
run(command, cwd=record['directory'])
raw = obj.read_bytes()
info = macho(raw)
require(info['kind'] == 1, 'Require actual ARM64 subtype-0 Mach-O object')
build_version = [struct.unpack_from('<2I', raw, at + 8) for command_id, at, _ in info['commands']
                 if command_id == 0x32]
require(build_version == [(2, 0x110000)], 'Require iOS17 build target')
symbol_command = next(at for command_id, at, _ in info['commands'] if command_id == 2)
symbol_offset, symbol_count, strings, _ = struct.unpack_from('<4I', raw, symbol_command + 8)
symbols = []
for index in range(symbol_count):
    name_offset, kind, _, _, address = struct.unpack_from('<IBBHQ', raw, symbol_offset + index * 16)
    start = strings + name_offset
    symbols.append((raw[start:raw.index(b'\0', start)].decode(), address, kind))
vtable = next(address for name, address, _ in symbols if name == '__ZTV18ShengPlatformPower')
relocations = {}
for segment in info['segments']:
    for section in segment['sections']:
        if section['va'] <= vtable < section['va'] + section['size']:
            relocation_offset, relocation_count = struct.unpack_from('<2I', raw,
                                                                       section['command_offset'] + 56)
            for index in range(relocation_count):
                offset, bits = struct.unpack_from('<2I', raw, relocation_offset + index * 8)
                if bits >> 27 & 1 and bits >> 28 == 0 and bits >> 25 & 3 == 3:
                    relocations[section['va'] + offset] = symbols[bits & 0xffffff][0]
entries = [relocations.get(vtable + 16 + index * 8) for index in range(340)]
require(all(entries) and vtable + 16 + 340 * 8 not in relocations, 'Exact 340-entry provider table')
candidate = reference.read_bytes()
meta = macho(candidate)
native_names = {name: address for address, names in exports(candidate, meta).items() for name in names}


def pointer(address):
    offset = backed_offset(meta['segments'], address, 8, len(candidate))
    return struct.unpack_from('<Q', candidate, offset)[0]


bindings = {'__ZN9ApplePMGRC2EPK11OSMetaClass': 0xfffffff0049f003c,
            '__ZN9ApplePMGRD2Ev': 0xfffffff0049f019c,
            '__ZN9ApplePMGR10gMetaClassE': 0xfffffff006adf490}
for slot, name in enumerate(entries):
    if slot in (0, 1, 7) or 168 <= slot < 340 and slot not in (320, 321):
        require('18ShengPlatformPower' in name, f'Own guard/lifecycle required at slot {slot}')
    elif slot in (320, 321):
        require('9ApplePMGR' in name, 'Only actual original AON implementations inherited')
        bindings[name] = pointer(0xfffffff005ce26d8 + slot * 8)
    else:
        require(native_names.get(name) == pointer(native_names['__ZTV6IOPMGR'] + 16 + slot * 8),
                f'Native IOPMGR/IOService entry differs at {slot}')
undefined = {name for name, _, kind in symbols if kind == 1 and 'ApplePMGR' in name}
require(undefined == set(bindings), 'All and only audited original base imports')
bindings.update({'_sheng_original_pmgr_nub_create': 0xfffffff004a22568,
                 '_sheng_original_pmgr_nub_read': 0xfffffff004a24adc,
                 '_sheng_original_pmgr_nub_write': 0xfffffff004a230ec})
assembly = OUT / 'original-bindings.S'
assembly.write_text(''.join(f'.globl {name}\n.set {name}, {address:#x}\n'
                            for name, address in bindings.items()))
sdk = run(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
run(['xcrun', 'clang', '-target', 'arm64-apple-ios17.0', '-isysroot', sdk, '-c', assembly,
     '-o', OUT / 'original-bindings.o'])
late = OUT / 'ShengPlatformPower.late.o'
run(['llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
     '--globalize-symbol=__GLOBAL__sub_I_ShengPlatformPower.cpp', obj, late])


def text_section(blob):
    section = next(section for segment in macho(blob)['segments'] for section in segment['sections']
                   if section['name'] == '__text')
    return blob[section['fileoff']:section['fileoff'] + section['size']]


require(text_section(raw) == text_section(late.read_bytes()), 'Late registration cannot change instructions')
archive = OUT / 'libShengPlatformPower.a'
archive.unlink(missing_ok=True)
run(['xcrun', 'ar', 'rcs', archive, late, OUT / 'original-bindings.o'])
report = {
    'upstream_repository': 'https://github.com/UniXNU/UniXNU-sheng.git',
    'upstream_revision': UPSTREAM_REVISION,
    'source_sha256': source_digest,
    'reference': str(reference),
    'reference_sha256': hashlib.sha256(candidate).hexdigest(),
    'reference_report_sha256': hashlib.sha256(reference.with_suffix('.json').read_bytes()).hexdigest(),
    'original': str(original),
    'original_sha256': hashlib.sha256(original.read_bytes()).hexdigest(),
    'archive_sha256': hashlib.sha256(archive.read_bytes()).hexdigest(),
    'bindings': {name: hex(address) for name, address in bindings.items()},
    'virtual_entries': 340,
    'mode': 'opt-in lifecycle/publication/refusal instrument; not a functional power backend',
    'runtime_qualified': False,
    'original_executable_modified': False,
}
(OUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
print('PASS: ordinary ARM64/iOS17 build; exact native and original bindings; unimplemented power slots stop')
