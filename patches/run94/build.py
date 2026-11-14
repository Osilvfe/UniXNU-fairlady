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

CURRENT = DEVICE / 'out/current/run94'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run93/build/fairlady'
BOOT = DEVICE / 'artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, directory=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def main():
    if (OUTPUT / 'kernel/kernel.macho').exists() or BOOT.exists():
        raise ValueError('Refuse to overwrite a Run94 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    for name in ('boot-progress', 'kernel', 'display', 'data', 'owner-policy'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    objects = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    console = OUTPUT / 'boot-progress/BootProgress.c'
    shutil.copy2(PREVIOUS / 'boot-progress/BootProgress.c', console)
    for source in (DEVICE / 'drivers/BootProgress').glob('*.h'):
        shutil.copy2(source, console.parent / source.name)
    command('console-patch', ['git', 'apply', '--recount', '--unidiff-zero',
            '--directory=' + str(console.parent.relative_to(DEVICE)),
            str(DEVICE / 'patches/run94/console.patch')])
    probe = OUTPUT / 'display/UiProcessProbe.c'
    for name in ('UiProcessProbe.c', 'LsdStorageProbe.c', 'LsdStorageProbe.h'):
        shutil.copy2(DEVICE / 'drivers/Display' / name, probe.parent / name)
    shutil.copy2(DEVICE / 'out/current/run92/build/fairlady/volume-identities.h', probe.parent)
    sources = [('console', console, OUTPUT / 'boot-progress/BootProgress.o',
                DEVICE / 'out/current/run93/analysis/console-compile-command.json'),
               ('probe', probe, OUTPUT / 'display/UiProcessProbe.o',
                DEVICE / 'archive/evidence/run87/analysis/probe-compile-command.json'),
               ('storage', probe.parent / 'LsdStorageProbe.c', OUTPUT / 'display/LsdStorageProbe.o',
                DEVICE / 'out/build-support/run92/recipes/kern-exec-compile-command.json')]
    for name, source, target, recipe in sources:
        arguments = load_json(recipe)
        arguments[arguments.index('-xc') + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(target)
        arguments += ['-DXNU_FAIRLADY_LSD_LONGRUN=1']
        command(name + '-compile', arguments, objects / ('bsd/DEVELOPMENT' if name == 'storage' else 'osfmk/DEVELOPMENT'))
    archive = OUTPUT / 'boot-progress/libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(archive), str(OUTPUT / 'boot-progress/BootProgress.o'),
            str(DEVICE / 'out/build-support/run92/seeds/Entry.o'), str(OUTPUT / 'display/LsdStorageProbe.o')])
    old_display = DEVICE / 'out/current/run92/build/fairlady/display/libNativeLegacyDisplay.late.a'
    display = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    shutil.copy2(old_display, display)
    command('display-archive', ['xcrun', 'ar', 'rcs', str(display), str(OUTPUT / 'display/UiProcessProbe.o')])
    filelist = OUTPUT / 'kernel/link.filelist'
    previous = (PREVIOUS / 'kernel/link.filelist').read_text()
    filelist.write_text(previous)
    arguments = load_json(DEVICE / 'out/current/run93/analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    replacements = {PREVIOUS / 'boot-progress/libBootProgress.a': archive, old_display: display}
    for old, new in replacements.items():
        value = '-Wl,-force_load,' + str(old)
        assert arguments.count(value) == 1, value
        arguments[arguments.index(value)] = '-Wl,-force_load,' + str(new)
    reused = set(previous.splitlines())
    for value in arguments:
        if value.startswith('-Wl,-force_load,'):
            path = value.split('-Wl,-force_load,', 1)[1]
            if Path(path) not in replacements.values(): reused.add(path)
        elif value.endswith(('.o', '.a')) and Path(value).is_absolute():
            reused.add(value)
    hashes = {path: digest(Path(path)) for path in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {path: digest(Path(path)) for path in hashes}
    base = DEVICE / 'out/current/run92/build/fairlady'
    for relative in ('data/ram-data.img', 'data/ram-data.json', 'owner-policy/policy-report.json'):
        shutil.copy2(base / relative, OUTPUT / relative)
    paths = [source for _, source, _, _ in sources]
    paths += list((OUTPUT / 'boot-progress').glob('*.h')) + list((OUTPUT / 'display').glob('*.h'))
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
                  changed_objects=['BootProgress.o', 'UiProcessProbe.o'], added_objects=['LsdStorageProbe.o'],
                  longrun_rate_passes=4, warm_samples=512, fast_live_samples=64,
                  independent_readonly_data_worker=True, data_query_interval_ms=30000,
                  io_error_stack_captures_maximum=2, hud_rows=14,
                  runtime_behavior_workarounds_added=False, hardware_tested=False,
                  source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in paths})
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    packer['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
                   prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image')
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
