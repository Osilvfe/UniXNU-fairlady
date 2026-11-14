#!/usr/bin/env python3
"""Build and audit the fairlady no-hardware-watchdog compatibility service."""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'drivers/WatchdogCompat/NativeWatchdogCompat.cpp'
OUTPUT = ROOT / 'build/watchdog-compat'


def run(command, **kwargs):
    return subprocess.run([str(value) for value in command], check=True, **kwargs)


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    host_environment = dict(os.environ)
    host_environment['PATH'] = '/usr/bin:/bin'
    for name in ('CCC_OVERRIDE_OPTIONS', 'SDKROOT', 'CLT_PREFIX', 'XCTOOLCHAIN_PREFIX',
                 'CROSS_CLANG', 'CROSS_EXTRA_FLAGS', 'DARWIN_TRIPLE'):
        host_environment.pop(name, None)
    for name in ('abi', 'client'):
        host_test = OUTPUT / f'test-watchdog-{name}'
        run(['/usr/bin/c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
             '-I', SOURCE.parent / 'Test', SOURCE.parent / f'Test/{name}.cpp',
             '-o', host_test], env=host_environment)
        run([host_test], env=host_environment)

    recipe_path = ROOT / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json'
    recipe = json.loads(recipe_path.read_text().strip().rstrip(','))
    object_path = OUTPUT / 'NativeWatchdogCompat.o'
    command = []
    arguments = recipe['arguments']
    index = 0
    while index < len(arguments):
        argument = arguments[index]
        if argument == recipe['file']:
            command.append(str(SOURCE))
        elif argument == '-o':
            command.extend(['-o', str(object_path)])
            index += 1
        elif argument == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not argument.startswith('-W'):
            command.append(argument)
        index += 1
    command.extend([
        '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-c99-designator',
        '-Wno-reorder-init-list', '-Wno-deprecated-enum-enum-conversion',
        '-Wno-unnecessary-virtual-specifier', '-I', str(SOURCE.parent),
        '-I', str(ROOT / '.cache/xnu-work/osfmk'),
    ])
    (OUTPUT / 'compile-command.json').write_text(json.dumps(command, indent=2) + '\n')
    result = subprocess.run(command, cwd=recipe['directory'], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    (OUTPUT / 'compile.log').write_text(result.stdout)
    if result.returncode:
        raise SystemExit(result.stdout[-3500:])

    data = object_path.read_bytes()
    magic, cpu, subtype, kind, command_count, command_bytes = struct.unpack_from('<6I', data)
    if (magic, cpu, subtype, kind) != (0xfeedfacf, 0x100000c, 0, 1):
        raise SystemExit('Unexpected watchdog compatibility object architecture')
    offset = 32
    deployment = None
    for _ in range(command_count):
        command_id, length = struct.unpack_from('<II', data, offset)
        if command_id == 0x32:
            deployment = struct.unpack_from('<II', data, offset + 8)
        offset += length
    if deployment != (2, 0x110000):
        raise SystemExit(f'Unexpected watchdog compatibility deployment {deployment}')

    symbols = subprocess.check_output(['xcrun', 'nm', object_path], text=True)
    required = ('NativeWatchdogCompat', '_native_watchdog_compat_started',
                '_native_watchdog_compat_opens', '_native_watchdog_compat_checks',
                '_native_watchdog_compat_rejections')
    missing = [name for name in required if name not in symbols]
    if missing:
        raise SystemExit('Compiled watchdog object lacks: ' + ', '.join(missing))

    archive = OUTPUT / 'libWatchdogCompat.a'
    archive.unlink(missing_ok=True)
    run(['xcrun', 'ar', 'rcs', archive, object_path])
    report = {
        'component': 'WatchdogCompat',
        'service_class': 'NativeWatchdogCompat',
        'userspace_alias': 'IOWatchdog',
        'connection_type': 1,
        'implemented_selectors': {'0': {'name': 'CheckEnabled', 'scalar_output': 0}},
        'other_selectors_fail_closed': True,
        'administrator_only': True,
        'hardware_watchdog_available': False,
        'pmu_boot_stage_registry_only': True,
        'accepted_registry_properties': {'IOPMUBootStage': 'administrator, single OSNumber, value 0xff'},
        'hardware_pmu_available': False,
        'matching_properties': {'IOPMUPrimary': {'type': 'OSNumber', 'value': 1, 'bits': 32}},
        'hardware_access': False,
        'source_sha256': hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
        'object_sha256': hashlib.sha256(data).hexdigest(),
        'archive_sha256': hashlib.sha256(archive.read_bytes()).hexdigest(),
        'host_abi_test_passed': True,
        'source_client_test_passed': True,
        'hardware_tested': False,
    }
    (OUTPUT / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: watchdog ABI host test, ARM64/iOS17 -Werror build and fail-closed audit')


if __name__ == '__main__':
    main()
