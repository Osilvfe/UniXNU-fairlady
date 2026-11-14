import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json

CURRENT = DEVICE / 'out/current/run95'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run94/build/fairlady'
BOOT = DEVICE / 'artifacts/current/run95/UniXNU-fairlady-run95-expanded-memory-boot.img'
SDK = DEVICE / 'out/build-support/xnu-sdk'
OWNED_BYTES = 4 * 1024**3
DATA_BYTES = 1024**3


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, directory=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def prepare_data():
    profile = runpy.run_path(str(DEVICE / 'patches/run92/profile.py'))
    tools = DEVICE / 'out/user-tools/apfsprogs'
    assert digest(tools / 'apfsprogs.pkg.tar.zst') == 'b34a05c92dfd87da9fdf8224512319e44bfdc02eaed2acfd6963cd3d2b33b0f6'
    raw = OUTPUT / 'data/ram-data.raw.img'
    seed = OUTPUT / 'data/ram-data.img'
    with raw.open('xb') as stream:
        stream.truncate(DATA_BYTES)
    command('format-data', [str(tools / 'usr/bin/mkapfs'), '-L', 'Fairlady21H461RAM',
            '-U', profile['CONTAINER_UUID'], '-u', profile['DATA_UUID'], str(raw)])
    command('check-data', [str(tools / 'usr/bin/apfsck'), str(raw)])
    owner = runpy.run_path(str(DEVICE / 'scripts/build-fairlady-owner-policy.py'))
    with raw.open('rb') as stream:
        actual, block_size = owner['volume_uuid'](stream, 0)
    assert str(actual).upper() == profile['DATA_UUID'] and block_size == 4096
    helper = SDK / 'drivers/DarwinBoot/Test/packed_ramdisk.py'
    shutil.copy2(helper, ANALYSIS / 'packed_ramdisk.py')
    packed = runpy.run_path(str(ANALYSIS / 'packed_ramdisk.py'))
    report = packed['pack'](raw, seed)
    assert report['bytes'] == DATA_BYTES and report['sha256'] == digest(raw)
    report.update(path=str(seed), raw_path=str(raw), volume_uuid=profile['DATA_UUID'],
                  container_uuid=profile['CONTAINER_UUID'], source_os_build='21H461',
                  empty_seed=True, encrypted=False, persistent=False, old_data_reused=False,
                  apfsck_passed=True, packer_source_sha256=digest(helper))
    seed.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    print('1 GiB APFS checked and losslessly packed: ' + str(seed.stat().st_size) + ' bytes', flush=True)


def main():
    if (OUTPUT / 'kernel/kernel.macho').exists() or BOOT.exists():
        raise ValueError('Refuse to overwrite a Run95 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    for name in ('boot-progress', 'kernel', 'data', 'owner-policy'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    prepare_data()
    console = OUTPUT / 'boot-progress/BootProgress.c'
    shutil.copy2(PREVIOUS / 'boot-progress/BootProgress.c', console)
    for header in (PREVIOUS / 'boot-progress').glob('*.h'):
        shutil.copy2(header, console.parent / header.name)
    command('console-patch', ['git', 'apply', '--recount', '--unidiff-zero',
            '--directory=' + str(console.parent.relative_to(DEVICE)),
            str(DEVICE / 'patches/run95/console.patch')])
    objects = SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    arguments = load_json(DEVICE / 'out/current/run94/analysis/console-compile-command.json')
    arguments[arguments.index('-xc') + 1] = str(console)
    arguments[arguments.index('-o') + 1] = str(console.with_suffix('.o'))
    command('console-compile', arguments, objects / 'osfmk/DEVELOPMENT')
    archive = console.parent / 'libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(archive), str(console.with_suffix('.o')),
            str(DEVICE / 'out/build-support/run92/seeds/Entry.o'),
            str(PREVIOUS / 'display/LsdStorageProbe.o')])
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_bytes((PREVIOUS / 'kernel/link.filelist').read_bytes())
    arguments = load_json(DEVICE / 'out/current/run94/analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    old = '-Wl,-force_load,' + str(PREVIOUS / 'boot-progress/libBootProgress.a')
    assert arguments.count(old) == 1
    arguments[arguments.index(old)] = '-Wl,-force_load,' + str(archive)
    reused = set(filelist.read_text().splitlines())
    for value in arguments:
        if value.startswith('-Wl,-force_load,'):
            path = value.split('-Wl,-force_load,', 1)[1]
            if Path(path) != archive:
                reused.add(path)
        elif value.endswith(('.o', '.a')) and Path(value).is_absolute():
            reused.add(value)
    hashes = {path: digest(Path(path)) for path in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {path: digest(Path(path)) for path in hashes}
    shutil.copy2(PREVIOUS / 'owner-policy/policy-report.json', OUTPUT / 'owner-policy/policy-report.json')
    sources = [console, *console.parent.glob('*.h')]
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
                  changed_objects=['BootProgress.o'], run94_diagnostics_unchanged=True,
                  requested_owned_memory_bytes=OWNED_BYTES, logical_ram_data_bytes=DATA_BYTES,
                  ram_data_sparse=True, ram_data_persistent=False, hud_rows=14,
                  actual_uefi_allocation_observed=False, hardware_tested=False,
                  source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources})
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    packer['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
                   prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
                   owned_memory_bytes=OWNED_BYTES, data_bytes=DATA_BYTES, packed_ramdisk=True)
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
