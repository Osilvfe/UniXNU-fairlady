#!/usr/bin/env python3
"""Prelink the source Run 37 kernel without the legacy absolute-address patcher."""

import argparse
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys


DEVICE = Path(__file__).resolve().parents[1]
KERNELCACHE_SHA256 = 'f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7'
ROOTS = (
    'com.apple.AppleFSCompression.AppleFSCompressionTypeZlib',
    'com.apple.driver.AppleARMPlatform',
    'com.apple.driver.AppleARMWatchdogTimer',
    'com.apple.driver.AppleEffaceableStorage',
    'com.apple.driver.AppleMobileFileIntegrity',
    'com.apple.driver.ApplePMGR',
    'com.apple.filesystems.apfs',
    'com.apple.iokit.CoreAnalyticsFamily',
    'com.apple.iokit.IOCryptoAcceleratorFamily',
    'com.apple.iokit.IOReportFamily',
    'com.apple.iokit.IOSlowAdaptiveClockingFamily',
    'com.apple.iokit.IOStorageFamily',
    'com.apple.kec.corecrypto',
    'com.apple.kext.CoreTrust',
    'com.apple.security.AppleImage4',
)
COMPATIBILITY = (
    ('com.apple.security.AppleImage4', 0xc620, '000700b4', '1f2003d5', 'manifest-presence'),
    ('com.apple.security.AppleImage4', 0x160bc, 'c1040054', '1f2003d5', 'manifest-comparison'),
    ('com.apple.driver.AppleMobileFileIntegrity', 0x4b38, '200e00b4', '0f000014', 'non-Apple-PMGR'),
    ('com.apple.driver.AppleMobileFileIntegrity', 0xaf20, '00040035', '1f2003d5', 'development-cs-enforcement'),
)

REQUIRED_PRELINK_QUALIFICATIONS = (
    'instruction_relocation_complete',
    'abi_qualified',
    'register_dataflow_qualified',
    'loadable',
)


def require_loadable_prelink(report):
    missing = [name for name in REQUIRED_PRELINK_QUALIFICATIONS if report.get(name) is not True]
    if missing:
        raise ValueError('prelink candidate is not loadable: ' + ', '.join(missing))


def apply_compatibility(data, modules):
    pending = []
    for identifier, relative, original, replacement, reason in COMPATIBILITY:
        segment = modules[identifier]
        before, after = bytes.fromhex(original), bytes.fromhex(replacement)
        if segment['initprot'] != 5 or segment['maxprot'] & 2:
            raise ValueError(f'{identifier}: expected read-only executable module text')
        if relative + len(before) > segment['filesize']:
            raise ValueError(f'{identifier}: compatibility site outside module text')
        offset = segment['fileoff'] + relative
        if data[offset:offset + len(before)] != before:
            raise ValueError(f'{identifier}+{relative:#x}: unknown original instruction')
        pending.append((offset, before, after, identifier, relative, reason))
    result = bytearray(data)
    report = []
    for offset, before, after, identifier, relative, reason in pending:
        result[offset:offset + len(before)] = after
        report.append({'component': identifier, 'text_offset': hex(relative),
                       'file_offset': offset, 'before': before.hex(), 'after': after.hex(),
                       'reason': reason, 'source_available': False})
    return bytes(result), report


def check_source(data):
    checker = runpy.run_path(str(DEVICE / 'scripts/check-fairlady-kernel-features.py'))
    report = checker['check_features'](data)
    segments, symbols = checker['read_macho'](data)

    def content(address, length):
        matches = [segment for segment in segments
                   if segment[0] <= address and address + length <= segment[0] + segment[3]]
        if len(matches) != 1:
            raise ValueError('unbacked regression feature')
        base, virtual_size, offset, file_size, protection = matches[0]
        return data[offset + address - base:offset + address - base + length]

    version = symbols.get('_fairlady_regression_version')
    if version is None or content(version, 4) != struct.pack('<I', 37):
        raise ValueError('expected source Run 37 regression ABI')
    report['native_pan_copyio'] = {}
    for name in ('_copyin', '_copyout', '_copyinstr'):
        if name not in symbols:
            raise ValueError(f'missing copyio symbol: {name}')
        address = symbols[name]
        end = min(value for value in symbols.values() if value > address)
        code = content(address, end - address)
        words = [word[0] for word in struct.iter_unpack('<I', code)]
        reads = [index for index, word in enumerate(words) if word & 0xffffffe0 == 0xd5384260]
        clear = [index for index, word in enumerate(words) if word == 0xd500409f]
        restore = [index for index, word in enumerate(words) if word == 0xd500419f]
        if not any(first < second < third for first in reads for second in clear for third in restore):
            raise ValueError(f'{name}: native PAN management missing')
        report['native_pan_copyio'][name] = hex(address)
    return report


def prelink(kernel, original, kit):
    if hashlib.sha256(original).hexdigest() != KERNELCACHE_SHA256:
        raise ValueError('refusing an unknown original kernelcache')
    source_features = check_source(kernel)
    sys.path.insert(0, str(kit))
    from emit_prelink import emit
    from native_prelink import backed_offset, macho, unserialize_xml

    image, report = emit(kernel, original, list(ROOTS), -0x1000000,
                         {'com.apple.driver.AppleMobileFileIntegrity': 0xfffffff005ab4ae0})
    require_loadable_prelink(report)
    parent = macho(image)['segments']
    info = next(segment for segment in parent if segment['name'] == '__PRELINK_INFO')
    offset = backed_offset(parent, info['va'], info['filesize'], len(image))
    metadata = unserialize_xml(image[offset:offset + info['filesize']])
    modules = {}
    for entry in metadata['_PrelinkInfoDictionary']:
        identifier = entry['CFBundleIdentifier']
        if identifier not in {site[0] for site in COMPATIBILITY}:
            continue
        offset = backed_offset(parent, entry['_PrelinkExecutableLoadAddr'], 32, len(image))
        module = macho(image, offset)
        text = next(segment for segment in module['segments'] if segment['name'] == '__TEXT_EXEC')
        modules[identifier] = {**text, 'fileoff': backed_offset(parent, text['va'], text['filesize'], len(image))}
    final, exceptions = apply_compatibility(image, modules)
    report.update(source_features=source_features, regression_version=37,
                  kernelcache_sha256=KERNELCACHE_SHA256,
                  pre_compatibility_sha256=hashlib.sha256(image).hexdigest(),
                  candidate_sha256=hashlib.sha256(final).hexdigest(),
                  binary_compatibility_exceptions=exceptions,
                  trust_cache_null_dereference_bypass=False,
                  legacy_absolute_kernel_patcher_used=False,
                  original_corecrypto_text_modified=False,
                  runtime_qualified=False)
    return final, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', type=Path, required=True)
    parser.add_argument('--kernelcache', type=Path, required=True)
    parser.add_argument('--kit', type=Path, default=DEVICE / 'out/run37-controller/kits/XnuPrelink')
    parser.add_argument('--output', type=Path, required=True)
    arguments = parser.parse_args()
    if arguments.output.exists() or arguments.output.with_suffix('.json').exists():
        parser.error('refusing to overwrite an existing candidate or report')
    try:
        image, report = prelink(arguments.kernel.read_bytes(), arguments.kernelcache.read_bytes(), arguments.kit)
        arguments.output.parent.mkdir(parents=True, exist_ok=True)
        with arguments.output.open('xb') as stream:
            stream.write(image)
        with arguments.output.with_suffix('.json').open('x') as stream:
            json.dump(report, stream, indent=2)
            stream.write('\n')
    except (OSError, ValueError, KeyError, StopIteration) as error:
        parser.exit(1, f'FAIL: {error}\n')
    print(f'Run 37 prelinked candidate: {len(image)} bytes, {report["candidate_sha256"]}; runtime unqualified')


if __name__ == '__main__':
    main()
