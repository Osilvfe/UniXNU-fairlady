#!/usr/bin/env python3
"""Build an experimental Run 40 image from a source-built prelinked kernel.

The trusted Run 36 Shim, UEFI firmware, DTB and boot signature stay byte for
byte unchanged. The kernel and optional arguments/exact original 20H392
trust sidecar are replaced in the fixed-size FAT payload. The prelink report is
copied into the image report unchanged; this script never promotes its
qualification flags.
"""

import argparse
import gzip
import hashlib
import json
import os
import re
import shlex
import shutil
import struct
import subprocess
import tempfile
import tomllib
import zlib
from pathlib import Path
import runpy


DEVICE = Path(__file__).resolve().parents[1]
BASELINE_IMAGE = DEVICE.parent / 'UniXNU-fairlady-run36-boot.img'
BASELINE_IMAGE_SHA256 = '8fc78049de1adce2b145ebfee318ce1839fb237b708216a40de38f82f89f03ea'
SHIM_SHA256 = 'd5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8'
FD_SHA256 = 'a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b'
DTB_SHA256 = '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
FAT_SHA256 = '7835ca68637f3a47c77a522f3b58f3d948163588d6b36e2003ac0e1d31cd5cdb'
KERNEL_PATH = 'EFI/UniXNU/Payloads/kernel.macho'
CONFIG_PATH = 'EFI/UniXNU/unixnu.toml'
TRUST_PATH = KERNEL_PATH + '.trustcache'
ADT_PATH = KERNEL_PATH + '.adt'
DATA_PATH = 'EFI/UniXNU/Payloads/scratch-data.img'
REQUIRED_COMPONENTS = {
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
}
REQUIRED_SYMBOLS = {
    '_cs_native4k_hash_cache_version',
    '_cs_native4k_prepare',
    '_native_verified_block_root_authorized',
    '_native_verified_root_probe',
    '_native_owner_cache_mount_status',
}
KERNEL_READ_LIMIT = 128 * 1024 * 1024
WINDOW_SIZE = 256 * 1024 * 1024
BLOCK_SIZE = 2 * 1024 * 1024


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def align(value, alignment=4096):
    return (value + alignment - 1) & -alignment


def require_digest(data, expected, label):
    actual = sha256(data)
    if actual != expected:
        raise ValueError(f'{label} SHA256 {actual} is not the approved {expected}')


def tool(name):
    path = shutil.which(name)
    if path is None:
        raise ValueError(f'required mtools command is unavailable: {name}')
    return path


def extract_fat(fat, destination):
    destination.mkdir(parents=True, exist_ok=True)
    subprocess.run([tool('mcopy'), '-s', '-o', '-i', str(fat), '::/', str(destination)],
                   check=True, capture_output=True)


def fat_files(fat, destination, excluded=(KERNEL_PATH,)):
    extract_fat(fat, destination)
    excluded = set(excluded)
    result = {}
    for path in sorted(destination.rglob('*')):
        if not path.is_file():
            continue
        relative = path.relative_to(destination).as_posix()
        if relative not in excluded:
            result[relative] = sha256(path.read_bytes())
    return result


def read_fat_file(fat, path):
    descriptor, extracted_name = tempfile.mkstemp(prefix='run40-fat-file-')
    os.close(descriptor)
    extracted = Path(extracted_name)
    try:
        subprocess.run([tool('mcopy'), '-o', '-i', str(fat),
                        '::/' + path, str(extracted)], check=True, capture_output=True)
        return extracted.read_bytes()
    finally:
        extracted.unlink(missing_ok=True)


def append_kernel_args(config, additions, removals=()):
    text = config.decode()
    if any(not re.fullmatch(r'[A-Za-z0-9_.+=-]+', argument) for argument in additions):
        raise ValueError('kernel arguments contain unsupported characters')
    document = tomllib.loads(text)
    entries = [entry for entry in document.get('entry', [])
               if entry.get('type') == 'xnu' and entry.get('path') == 'Payloads/kernel.macho']
    if len(entries) != 1 or not isinstance(entries[0].get('args'), str):
        raise ValueError('baseline must have exactly one XNU kernel entry with arguments')
    old = shlex.split(entries[0]['args'])
    if len(set(removals)) != len(removals) or any(argument not in old for argument in removals):
        raise ValueError('refusing duplicate or absent kernel argument removals')
    if any(argument in old for argument in additions) or len(set(additions)) != len(additions):
        raise ValueError('refusing duplicate kernel arguments')
    old_line = f'args = "{entries[0]["args"]}"'
    if text.count(old_line) != 1:
        raise ValueError('XNU argument line is not uniquely representable')
    new = [argument for argument in old if argument not in removals] + additions
    updated = text.replace(old_line, f'args = "{shlex.join(new)}"', 1).encode()
    parsed = tomllib.loads(updated.decode())
    selected, = [entry for entry in parsed['entry']
                 if entry.get('type') == 'xnu' and entry.get('path') == 'Payloads/kernel.macho']
    if shlex.split(selected['args']) != new:
        raise ValueError('updated XNU arguments failed round-trip validation')
    return updated, {'before': old, 'after': new, 'added': additions, 'removed': list(removals)}


def check_boot_probes(config, allow_probe_panic=False):
    entries = [entry for entry in tomllib.loads(config.decode()).get('entry', [])
               if entry.get('type') == 'xnu' and entry.get('path') == 'Payloads/kernel.macho']
    if len(entries) != 1 or not isinstance(entries[0].get('args'), str):
        raise ValueError('require exactly one XNU entry with kernel arguments')
    for argument in shlex.split(entries[0]['args']):
        key, separator, value = argument.partition('=')
        if key != 'native-ufs-probe':
            continue
        if not separator or not value:
            raise ValueError('native-ufs-probe needs an explicit numeric value')
        if int(value, 0) != 0 and not allow_probe_panic:
            raise ValueError('nonzero native-ufs-probe can intentionally panic; use --allow-ufs-probe-panic only for diagnostics')


def replace_kernel(fat, kernel, output, append_arguments=(), trust_cache=None, remove_arguments=(), owned_memory_size=None, data_ramdisk=None):
    shutil.copyfile(fat, output)
    subprocess.run([tool('mdel'), '-i', str(output),
                    '::/' + KERNEL_PATH], check=True, capture_output=True)
    subprocess.run([tool('mcopy'), '-m', '-o', '-i', str(output), str(kernel),
                    '::/' + KERNEL_PATH], check=True, capture_output=True)
    if trust_cache:
        trust_data = trust_cache.read_bytes()
        runpy.run_path(str(DEVICE / 'scripts/build-fairlady-system-trust.py'))['check_bundle'](trust_data)
        subprocess.run([tool('mcopy'), '-m', '-o', '-i', str(output), str(trust_cache),
                        '::/' + TRUST_PATH], check=True, capture_output=True)
        if read_fat_file(output, TRUST_PATH) != trust_data:
            raise ValueError('FAT trust-cache readback differs from the verified input')
    config_change = None
    if append_arguments or remove_arguments or data_ramdisk:
        original_config = read_fat_file(output, CONFIG_PATH)
        updated_config, config_change = append_kernel_args(original_config, list(append_arguments), remove_arguments)
        if data_ramdisk:
            parsed = tomllib.loads(updated_config.decode())
            entries = [entry for entry in parsed.get('entry', []) if entry.get('type') == 'xnu']
            if len(entries) != 1 or 'initrd' in entries[0]:
                raise ValueError('RAM Data requires one XNU entry without an existing initrd')
            marker = b'path = "Payloads/kernel.macho"\n'
            if updated_config.count(marker) != 1:
                raise ValueError('RAM Data XNU path is not the pinned source profile')
            updated_config = updated_config.replace(marker, marker + b'initrd = "Payloads/scratch-data.img"\n')
            subprocess.run([tool('mcopy'), '-m', '-o', '-i', str(output), str(data_ramdisk),
                            '::/' + DATA_PATH], check=True, capture_output=True)
            if read_fat_file(output, DATA_PATH) != data_ramdisk.read_bytes():
                raise ValueError('FAT RAM Data readback differs from the input seed')
        descriptor, config_name = tempfile.mkstemp(prefix='run40-config-', suffix='.toml')
        os.close(descriptor)
        staged_config = Path(config_name)
        try:
            staged_config.write_bytes(updated_config)
            subprocess.run([tool('mcopy'), '-m', '-o', '-i', str(output), str(staged_config),
                            '::/' + CONFIG_PATH], check=True, capture_output=True)
            if read_fat_file(output, CONFIG_PATH) != updated_config:
                raise ValueError('FAT config readback differs from the updated config')
        finally:
            staged_config.unlink(missing_ok=True)
    descriptor, extracted_name = tempfile.mkstemp(prefix='run40-kernel-', suffix='.macho')
    os.close(descriptor)
    extracted = Path(extracted_name)
    try:
        subprocess.run([tool('mcopy'), '-o', '-i', str(output),
                        '::/' + KERNEL_PATH, str(extracted)],
                       check=True, capture_output=True)
        if extracted.read_bytes() != kernel.read_bytes():
            raise ValueError('FAT kernel readback differs from the input kernel')
    finally:
        extracted.unlink(missing_ok=True)
    memory_change = None
    if owned_memory_size is not None:
        original_tree = read_fat_file(output, ADT_PATH)
        generator = runpy.run_path(str(DEVICE / 'scripts/make-fairlady-adt.py'))
        board = tomllib.loads((DEVICE / 'board.toml').read_text())
        updated_tree, old_memory_size = generator['resize_owned_memory'](
            original_tree, owned_memory_size, board['payload']['adt']['root_match_volume_uuid'],
            ram_data=data_ramdisk is not None)
        with tempfile.TemporaryDirectory(prefix='fairlady-owned-memory-') as directory:
            tree_file = Path(directory) / 'kernel.macho.adt'
            tree_file.write_bytes(updated_tree)
            subprocess.run([tool('mcopy'), '-m', '-o', '-i', str(output), str(tree_file),
                            '::/' + ADT_PATH], check=True, capture_output=True)
        if read_fat_file(output, ADT_PATH) != updated_tree:
            raise ValueError('FAT ADT readback differs from the source-generated memory profile')
        memory_change = dict(before=old_memory_size, requested=owned_memory_size,
                             allocation_confirmed_on_hardware=False)
    return config_change, memory_change


def check_prelink(report, kernel):
    if report.get('candidate_sha256') != sha256(kernel):
        raise ValueError('prelink report does not describe the supplied kernel')
    if report.get('candidate_bytes') != len(kernel):
        raise ValueError('prelink report candidate length differs from the supplied kernel')
    if not REQUIRED_COMPONENTS.issubset(set(report.get('components', []))):
        raise ValueError('prelink report is missing required Apple components')
    for name in ('instruction_relocation_complete', 'abi_qualified',
                 'register_dataflow_qualified', 'loadable'):
        if not isinstance(report.get(name), bool):
            raise ValueError(f'prelink report lacks boolean {name}')
    if report.get('runtime_qualified') is not False:
        raise ValueError('an unbooted source prelink must remain runtime_qualified=false')


def check_symbols(kernel, required=REQUIRED_SYMBOLS):
    result = subprocess.run(['llvm-nm', str(kernel)], check=True,
                            capture_output=True, text=True)
    names = {line.split()[-1] for line in result.stdout.splitlines() if line.split()}
    missing = sorted(set(required) - names)
    if missing:
        raise ValueError('prelinked kernel lacks required source symbols: ' + ', '.join(missing))


def check_darwinboot_kernel(data):
    if len(data) > KERNEL_READ_LIMIT:
        raise ValueError('kernel exceeds DarwinBoot SIZE_128MB read limit')
    magic, cpu, subtype, _, command_count, command_size = struct.unpack_from('<6I', data, 0)
    if (magic, cpu, subtype) != (0xfeedfacf, 0x100000c, 0) or command_count > 64:
        raise ValueError('kernel is not an ARM64 Mach-O with at most 64 load commands')
    offset = 32
    segments, entry = [], None
    for _ in range(command_count):
        command, length = struct.unpack_from('<II', data, offset)
        if length < 8 or length % 8 or offset + length > 32 + command_size:
            raise ValueError('kernel load command extent is invalid')
        if command == 0x19:
            name, va, size, file_offset, file_size, _, protection, _, _ = struct.unpack_from(
                '<16s4Q4I', data, offset + 8)
            segments.append((name.rstrip(b'\0').decode(), va, size,
                             file_offset, file_size, protection))
        elif command == 0x5:
            if length < 280 or entry is not None:
                raise ValueError('kernel must have exactly one complete LC_UNIXTHREAD')
            entry, = struct.unpack_from('<Q', data, offset + 272)
        offset += length
    if offset != 32 + command_size or not segments or entry is None:
        raise ValueError('kernel Mach-O commands are incomplete')
    for name, va, size, file_offset, file_size, _ in segments:
        if (file_size > size or file_offset + file_size > len(data) or
                size > WINDOW_SIZE):
            raise ValueError(f'kernel segment {name} is not file-backed within bounds')
    for index, left in enumerate(segments):
        for right in segments[index + 1:]:
            if left[1] < right[1] + right[2] and right[1] < left[1] + left[2]:
                raise ValueError(f'kernel segments {left[0]} and {right[0]} overlap')
    base = min(segment[1] for segment in segments)
    end = max(segment[1] + segment[2] for segment in segments)
    if base % 4096 or entry % 4 or end - base > WINDOW_SIZE - BLOCK_SIZE:
        raise ValueError('kernel base, entry or VA window violates DarwinBoot')
    if not any(va <= entry < va + size and protection & 1 and entry - va < file_size
               for _, va, size, _, file_size, protection in segments):
        raise ValueError('kernel entry point is not file-backed executable text')
    return {'bytes': len(data), 'segments': len(segments), 'base': base,
            'end': end, 'span': end - base, 'entry': entry}


def build(arguments):
    baseline = arguments.baseline.resolve()
    kernel = arguments.kernel.resolve()
    output = arguments.output.resolve()
    output_fat = arguments.output_fat.resolve()
    if baseline == output:
        raise ValueError('refusing to overwrite the Run 36 baseline')
    unpack = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    _, shim, firmware, original_fat, dtb, signature = unpack['unpack_baseline'](baseline)
    if sha256(original_fat) != FAT_SHA256:
        raise ValueError('Run 36 FAT digest differs from the recorded baseline')
    prelink = json.loads(arguments.prelink_report.read_text())
    append_arguments = arguments.append_kernel_arg or []
    remove_arguments = arguments.remove_kernel_arg or []
    data_ramdisk = getattr(arguments, 'data_ramdisk', None)
    data_report = None
    if data_ramdisk:
        if arguments.owned_memory_size is None:
            raise ValueError('RAM Data requires an explicit source-generated owned-memory ADT')
        data_report = json.loads(data_ramdisk.with_suffix('.json').read_text())
        seed = data_ramdisk.read_bytes()
        expected_uuid = runpy.run_path(str(DEVICE / 'scripts/prepare-fairlady-ram-data.py'))['VOLUME_UUID']
        if (data_report.get('sha256') != sha256(seed) or len(seed) != 0x2000000 or
                data_report.get('volume_uuid') != expected_uuid or
                data_report.get('empty_seed') is not True or data_report.get('persistent') is not False or
                data_report.get('encrypted') is not False or seed[32:36] != b'NXSB'):
            raise ValueError('RAM Data must be the identified fresh, unencrypted, disposable seed')
        if '-apfs_shared_datavolume' not in append_arguments:
            raise ValueError('RAM Data requires the explicit genuine shared-Data argument')
        store_probe = getattr(arguments, 'allow_readonly_store_probe', False)
        persistent = getattr(arguments, 'allow_persistent_data', False)
        if store_probe and persistent:
            raise ValueError('Read-only probe and persistent Data profiles are mutually exclusive')
        expected_persist = 'sheng-data-persist=2' if persistent else 'sheng-data-persist=1' if store_probe else 'sheng-data-persist=0'
        if expected_persist not in append_arguments or any(
                argument.startswith(('sheng-log=', 'sheng-data-reset=', 'sheng-aks=')) or
                argument.startswith('sheng-data-persist=') and argument != expected_persist or
                (store_probe or persistent) and argument.startswith('sheng-log-reserve=') and argument != 'sheng-log-reserve=1024'
                for argument in append_arguments):
            raise ValueError('Data profile forbids an incorrect store mode, device logs, reset and keystore-state modes')
        if persistent and ('sheng-log-reserve=1024' not in append_arguments or
                data_report.get('sha256') != 'f88c589516222aa19e44d6a7fae3b3b761d5640fd1b405886b721a68dd82842f'):
            raise ValueError('Persistent Data requires the exact Run58 seed and fixed 1 GiB reserve')
    config_changed = bool(append_arguments or remove_arguments or data_ramdisk)
    pmgr_report = None
    if 'sheng-pmgr=2' in append_arguments:
        if arguments.pmgr_report is None or not arguments.pmgr_report.is_file():
            raise ValueError('sheng-pmgr=2 requires --pmgr-report from the source archive build')
        pmgr_report = json.loads(arguments.pmgr_report.read_text())
        if (pmgr_report.get('original_executable_modified') is not False or
                pmgr_report.get('runtime_qualified') is not False or
                pmgr_report.get('source_sha256') !=
                'cf9abdfff931390a6d72162d92ba1c32544cde989cfecfabe06e2ee7a809efce'):
            raise ValueError('PMGR report does not describe the pinned unqualified source provider')
    kernel_data = kernel.read_bytes()
    trust_cache = arguments.trust_cache
    if trust_cache:
        runpy.run_path(str(DEVICE / 'scripts/build-fairlady-system-trust.py'))['check_bundle'](trust_cache.read_bytes())
    if kernel_data[:4] != b'\xcf\xfa\xed\xfe':
        raise ValueError('prelinked kernel is not a 64-bit little-endian Mach-O')
    check_prelink(prelink, kernel_data)
    if not arguments.allow_unqualified_prelink:
        raise ValueError('pass --allow-unqualified-prelink to build an experimental image')
    required_symbols = REQUIRED_SYMBOLS | ({'_sheng_pmgr_run'} if 'sheng-pmgr=2' in append_arguments else set())
    if getattr(arguments, 'allow_persistent_data', False):
        if not data_ramdisk or 'sheng-data-persist=2' not in append_arguments:
            raise ValueError('Persistent Data requires the identified seed and mode 2')
        required_symbols |= {'_native_fairlady_store_enable', '_fairlady_persistent_data_build',
                             '_native_owner_persistent_init', '_native_owner_persistent_error',
                             '_native_data_persist_state'}
        if b'Fairlady Data: strict bounded persistent overlay v1\0' not in kernel_data:
            raise ValueError('Strict persistent Data kernel marker absent')
    if getattr(arguments, 'allow_readonly_store_probe', False):
        if not data_ramdisk or 'sheng-data-persist=1' not in append_arguments:
            raise ValueError('Read-only store probe requires the identified RAM seed and mode 1')
        required_symbols |= {'_fairlady_store_probe_run', '_fairlady_store_probe_readonly_build', '_fairlady_store_probe'}
        if b'Fairlady store probe: physical writes disabled\0' not in kernel_data:
            raise ValueError('Read-only store probe kernel marker absent')
    check_symbols(kernel, required_symbols)
    load_layout = check_darwinboot_kernel(kernel_data)

    output_fat.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='run40-fat-') as temporary:
        temporary = Path(temporary)
        baseline_fat = temporary / 'baseline.fat'
        baseline_fat.write_bytes(original_fat)
        excluded = ((KERNEL_PATH,) + ((CONFIG_PATH,) if config_changed else ()) +
                    ((TRUST_PATH,) if trust_cache else ()) + ((ADT_PATH,) if arguments.owned_memory_size is not None else ()) +
                    ((DATA_PATH,) if data_ramdisk else ()))
        before = fat_files(baseline_fat, temporary / 'before', excluded)
        original_config = read_fat_file(baseline_fat, CONFIG_PATH)
        config_change, memory_change = replace_kernel(baseline_fat, kernel, output_fat, append_arguments,
                                                      trust_cache, remove_arguments, arguments.owned_memory_size, data_ramdisk)
        after = fat_files(output_fat, temporary / 'after', excluded)
        final_config = read_fat_file(output_fat, CONFIG_PATH)
        check_boot_probes(final_config, arguments.allow_ufs_probe_panic)
        if before != after:
            changed = sorted(set(before) ^ set(after) |
                             {name for name in before if before[name] != after.get(name)})
            raise ValueError('FAT changes escaped the kernel file: ' + ', '.join(changed))

    fat = output_fat.read_bytes()
    combined = shim + firmware + fat
    kernel_field = gzip.compress(combined, compresslevel=9, mtime=0) + dtb
    header = bytearray(baseline.read_bytes()[:4096])
    struct.pack_into('<I', header, 8, len(kernel_field))
    output_data = bytes(header) + kernel_field
    output_data += bytes(align(len(output_data)) - len(output_data))
    output_data += signature

    unpacker = zlib.decompressobj(16 + zlib.MAX_WBITS)
    recovered = unpacker.decompress(output_data[4096:4096 + len(kernel_field)])
    if (not unpacker.eof or recovered != combined or
            unpacker.unused_data != dtb or output_data[:8] != b'ANDROID!' or
            struct.unpack_from('<I', output_data, 40)[0] != 4 or
            struct.unpack_from('<I', output_data, 12)[0] != 0 or
            output_data[align(4096 + len(kernel_field)):] != signature):
        raise ValueError('Android boot v4 gzip/DTB/signature round trip failed')

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(output_data)
    report = {
        'baseline': str(baseline),
        'baseline_image_sha256': BASELINE_IMAGE_SHA256,
        'image': str(output),
        'image_bytes': len(output_data),
        'image_sha256': sha256(output_data),
        'header_version': 4,
        'ramdisk_bytes': 0,
        'boot_signature_bytes': len(signature),
        'gzip_bytes': len(kernel_field) - len(dtb),
        'dtb_bytes': len(dtb),
        'dtb_sha256': sha256(dtb),
        'shim_bytes': len(shim),
        'shim_sha256': sha256(shim),
        'fd_bytes': len(firmware),
        'fd_sha256': sha256(firmware),
        'payload_bytes': len(fat),
        'payload_sha256': sha256(fat),
        'payload_kernel_sha256': sha256(kernel_data),
        'payload_kernel_bytes': len(kernel_data),
        'darwinboot_load_layout': load_layout,
        'fat_other_files_unchanged': True,
        'fat_changed_files': list(excluded),
        'owned_memory_change': memory_change,
        'ram_data': data_report,
        'payload_trust_cache_sha256': sha256(read_fat_file(output_fat, TRUST_PATH)),
        'original_20h392_trust_modules': bool(trust_cache),
        'ufs_probe_panic_allowed': arguments.allow_ufs_probe_panic,
        'readonly_store_probe': getattr(arguments, 'allow_readonly_store_probe', False),
        'persistent_data_store': ({'mode': 2, 'encrypted': False, 'first_lba_4k': 0x762bafe,
                                   'blocks_4k': 8194, 'strict_seed_match': True,
                                   'automatic_reset': False} if getattr(arguments, 'allow_persistent_data', False) else None),
        'fat_files': before,
        'payload_config_before_sha256': sha256(original_config),
        'payload_config_after_sha256': sha256(final_config),
        'payload_kernel_arguments': config_change,
        'prelink_report': str(arguments.prelink_report.resolve()),
        'prelink_report_sha256': sha256(arguments.prelink_report.read_bytes()),
        'prelink_candidate_sha256': prelink['candidate_sha256'],
        'prelink_components': len(prelink['components']),
        'prelink_bindings': len(prelink['bindings']),
        'instruction_relocation_complete': prelink['instruction_relocation_complete'],
        'abi_qualified': prelink['abi_qualified'],
        'register_dataflow_qualified': prelink['register_dataflow_qualified'],
        'loadable': prelink['loadable'],
        'runtime_qualified': False,
        'hardware_tested': False,
        'source_only_kernel': True,
        'legacy_absolute_kernel_patcher_used': False,
        'pmgr_source_report': str(arguments.pmgr_report.resolve()) if pmgr_report else None,
        'pmgr_source_report_sha256': sha256(arguments.pmgr_report.read_bytes()) if pmgr_report else None,
        'pmgr_upstream_revision': pmgr_report.get('upstream_revision') if pmgr_report else None,
        'pmgr_source_sha256': pmgr_report.get('source_sha256') if pmgr_report else None,
        'qualification_warning': ('The upstream prelink generator marks this candidate '
                                  'unloadable; the image is for controlled bring-up only.'),
    }
    arguments.report.parent.mkdir(parents=True, exist_ok=True)
    arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, default=BASELINE_IMAGE)
    parser.add_argument('--kernel', type=Path, required=True)
    parser.add_argument('--prelink-report', type=Path, required=True)
    parser.add_argument('--pmgr-report', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--output-fat', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    trust_choice = parser.add_mutually_exclusive_group(required=True)
    trust_choice.add_argument('--trust-cache', type=Path, help='Use the exact original 20H392 static/System bundle')
    trust_choice.add_argument('--preserve-baseline-trust-cache', action='store_true',
                              help='Reproduce historical runs with the known mismatched baseline trust sidecar')
    parser.add_argument('--allow-unqualified-prelink', action='store_true')
    parser.add_argument('--allow-ufs-probe-panic', action='store_true',
                        help='Explicitly opt into nonzero native-ufs-probe diagnostic modes that may panic')
    store_choice = parser.add_mutually_exclusive_group()
    store_choice.add_argument('--allow-readonly-store-probe', action='store_true',
                        help='Require the source-gated store probe kernel; mode 1 only, RAM Data remains volatile')
    store_choice.add_argument('--allow-persistent-data', action='store_true',
                        help='Require the strict source-gated unixnu overlay; fixed window and seed, mode 2 only')
    parser.add_argument('--append-kernel-arg', action='append', default=[])
    parser.add_argument('--remove-kernel-arg', action='append', default=[])
    parser.add_argument('--owned-memory-size', type=lambda value: int(value, 0))
    parser.add_argument('--data-ramdisk', type=Path, help='Fresh disposable APFS seed with its identity JSON')
    arguments = parser.parse_args()
    report = build(arguments)
    print(json.dumps({key: report[key] for key in
                      ('image', 'image_bytes', 'image_sha256', 'payload_sha256',
                       'payload_kernel_sha256', 'loadable', 'runtime_qualified')}, indent=2))


if __name__ == '__main__':
    main()
