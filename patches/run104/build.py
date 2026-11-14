import json
import os
from pathlib import Path
import runpy
import shutil
import sys


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json

BASE = runpy.run_path(str(DEVICE / 'patches/run103/build.py'))
CURRENT = DEVICE / 'out/current/run104'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run103/build/fairlady'
SUPPORT = DEVICE / 'out/build-support/run92'
BOOT = DEVICE / 'artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img'
SDK = DEVICE / 'out/build-support/xnu-sdk'
digest = BASE['digest']
IDENTITY = BASE['IDENTITY']


def command(name, arguments, directory=DEVICE):
    import subprocess
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def main():
    if (OUTPUT / 'kernel/kernel.macho').exists() or BOOT.exists():
        raise ValueError('Refuse to overwrite a Run104 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    for name in ('boot-progress', 'kernel', 'display', 'data', 'owner-policy', 'initial-var', 'adt', 'xnu-source/bsd/kern'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    os.environ.update(load_json(SUPPORT / 'environment.json'))
    for relative in ('data/ram-data.img', 'data/ram-data.json', 'owner-policy/policy-report.json'):
        shutil.copy2(PREVIOUS / relative, OUTPUT / relative)
    console = OUTPUT / 'boot-progress/BootProgress.c'
    shutil.copy2(PREVIOUS / 'boot-progress/BootProgress.c', console)
    for header in (PREVIOUS / 'boot-progress').glob('*.h'):
        shutil.copy2(header, console.parent / header.name)
    command('console-patch', ['git', 'apply', '--recount', '--unidiff-zero',
            '--directory=' + str(console.parent.relative_to(DEVICE)), str(DEVICE / 'patches/run104/console.patch')])
    policy = runpy.run_path(str(Path(__file__).with_name('policy.py')))
    if any(not (ANALYSIS / 'original-jobs/System/Library/LaunchDaemons' / (label + '.plist')).exists() for label in policy['JOBS']):
        command('original-jobs-extract', ['7z', 'x', '-y', '-spd', '-o' + str(ANALYSIS / 'original-jobs'),
                str(DEVICE / 'out/ipsw/21H461/044-76040-038.dmg'),
                *('System/Library/LaunchDaemons/' + label + '.plist' for label in policy['JOBS'])])
    jobs = policy['qualify_jobs'](ANALYSIS / 'original-jobs')
    original_header = SUPPORT / 'sources/initial-var/FairladyInitialVarInput.h'
    header, payload, report = policy['generate'](original_header.read_text())
    (OUTPUT / 'initial-var/FairladyInitialVarInput.h').write_text(header)
    (ANALYSIS / 'disabled.plist').write_bytes(payload)
    report['original_jobs'] = jobs
    (ANALYSIS / 'policy-input.json').write_text(json.dumps(report, indent=2) + '\n')
    execution = OUTPUT / 'xnu-source/bsd/kern/kern_exec.c'
    shutil.copy2(SUPPORT / 'sources/xnu-source/bsd/kern/kern_exec.c', execution)
    shutil.copy2(SUPPORT / 'sources/volume-identities.h', OUTPUT / 'volume-identities.h')
    for path in (PREVIOUS / 'display').iterdir():
        if path.is_file():
            shutil.copy2(path, OUTPUT / 'display' / path.name)
    objects = SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    for name, source, recipe in (
            ('console', console, DEVICE / 'out/current/run103/analysis/console-compile-command.json'),
            ('kern-exec', execution, SUPPORT / 'recipes/kern-exec-compile-command.json')):
        arguments = load_json(recipe)
        arguments[arguments.index('-xc') + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kern_exec.o' if name == 'kern-exec' else source.with_suffix('.o'))
        if name == 'kern-exec':
            arguments = [value.replace(str(DEVICE / 'out/current/run92/build/fairlady') + '/', str(OUTPUT) + '/') for value in arguments]
            arguments = [value.replace(str(DEVICE / 'drivers/BootProgress'), str(console.parent)) for value in arguments]
            arguments = ['-I' + str(OUTPUT / 'initial-var') if value.endswith('/initial-var') and value.startswith('-I') else value for value in arguments]
        command(name + '-compile', arguments, objects / ('bsd' if name == 'kern-exec' else 'osfmk') / 'DEVELOPMENT')
    archive = console.parent / 'libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(archive), str(console.with_suffix('.o')),
            str(DEVICE / 'out/build-support/run92/seeds/Entry.o'),
            str(DEVICE / 'out/current/run94/build/fairlady/display/LsdStorageProbe.o')])
    filelist = OUTPUT / 'kernel/link.filelist'
    before = (PREVIOUS / 'kernel/link.filelist').read_text()
    old_execution = str(DEVICE / 'out/current/run92/build/fairlady/kernel/kern_exec.o')
    assert before.splitlines().count(old_execution) == 1
    filelist.write_text(before.replace(old_execution, str(OUTPUT / 'kernel/kern_exec.o')))
    arguments = load_json(DEVICE / 'out/current/run103/analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for old, new in ((PREVIOUS / 'boot-progress/libBootProgress.a', archive),
                     (PREVIOUS / 'display/libNativeLegacyDisplay.late.a', OUTPUT / 'display/libNativeLegacyDisplay.late.a')):
        value = '-Wl,-force_load,' + str(old)
        assert arguments.count(value) == 1
        arguments[arguments.index(value)] = '-Wl,-force_load,' + str(new)
    reused = set(filelist.read_text().splitlines()) - {str(OUTPUT / 'kernel/kern_exec.o')}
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
    adt_sources = [DEVICE / 'scripts/make-fairlady-adt.py', DEVICE / 'patches/run92/build-image.py']
    for source in adt_sources:
        shutil.copy2(source, OUTPUT / 'adt' / source.name)
    sources = [path for path in OUTPUT.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py')]
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
                  changed_objects=['BootProgress.o', 'kern_exec.o'], display_archive_identical_to_run103=True,
                  display_roles=['SpringBoard', 'chronod', 'liveactivitiesd'], frames_per_thread=16,
                  frozen_snapshot_passes=4, hud_rows=14, platform_identity=IDENTITY,
                  identity_seed_origin='existing manifest development ECID; not a measured hardware identifier',
                  requested_owned_memory_bytes=4 * 1024**3, logical_ram_data_bytes=1024**3,
                  disabled_jobs=list(policy['JOBS']), initial_var_entries=207, ram_only_isolation_experiment=True,
                  no_runtime_workarounds_added=False, hardware_tested=False,
                  source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources})
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    packer['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
                   prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
                   owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=IDENTITY)
    for source in adt_sources:
        assert digest(source) == digest(OUTPUT / 'adt' / source.name)
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
