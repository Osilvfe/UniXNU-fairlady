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
from fairlady_layout import load_json, relocate, resolve_path

CURRENT = DEVICE / 'out/current/run93'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run92/build/fairlady'
BOOT = DEVICE / 'artifacts/current/run93/UniXNU-fairlady-run93-precopy-hud-boot.img'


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
        raise ValueError('Refuse to overwrite a Run93 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    for name in ('boot-progress', 'kernel', 'xnu-source/iokit/Kernel', 'data', 'owner-policy'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    objects = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    sources = [('console', 'boot-progress/BootProgress.c', 'early-hud.patch', 'osfmk'),
               ('userclient', 'xnu-source/iokit/Kernel/IOUserClient.cpp', 'rpc-result.patch', 'iokit')]
    for name, relative, patch_name, directory in sources:
        source = OUTPUT / relative
        shutil.copy2(PREVIOUS / relative, source)
        command(name + '-patch', ['git', 'apply', '--recount', '--unidiff-zero',
                '--directory=' + str(source.parent.relative_to(DEVICE)),
                str(DEVICE / 'patches/run93' / patch_name)])
        arguments = load_json(DEVICE / 'out/build-support/run92/recipes' / (name + '-compile-command.json'))
        arguments = [value.replace(str(PREVIOUS), str(OUTPUT)) for value in arguments]
        if name == 'console':
            arguments.append('-DXNU_FAIRLADY_EARLY_HUD=1')
        command(name + '-compile', arguments, objects / directory / 'DEVELOPMENT')
    archive = OUTPUT / 'boot-progress/libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(archive), str(OUTPUT / 'boot-progress/BootProgress.o'),
            str(DEVICE / 'out/build-support/run92/seeds/Entry.o')])
    filelist = OUTPUT / 'kernel/link.filelist'
    previous = relocate((DEVICE / 'out/build-support/run92/link.filelist').read_text()).splitlines()
    old_client = str(PREVIOUS / 'kernel/IOUserClient.cpo')
    assert previous.count(old_client) == 1
    filelist.write_text('\n'.join(str(OUTPUT / 'kernel/IOUserClient.cpo') if value == old_client else value
                                 for value in previous) + '\n')
    arguments = load_json(DEVICE / 'out/build-support/run92/recipes/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    old_archive = '-Wl,-force_load,' + str(PREVIOUS / 'boot-progress/libBootProgress.a')
    assert arguments.count(old_archive) == 1
    arguments[arguments.index(old_archive)] = '-Wl,-force_load,' + str(archive)
    reused = set(previous) - {old_client}
    for value in arguments:
        if value.startswith('-Wl,-force_load,'):
            path = value.split('-Wl,-force_load,', 1)[1]
            if path != str(archive):
                reused.add(path)
        elif value.endswith(('.o', '.a')) and Path(value).is_absolute():
            reused.add(value)
    hashes = {path: digest(Path(path)) for path in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {path: digest(Path(path)) for path in hashes}
    for relative in ('data/ram-data.img', 'data/ram-data.json', 'owner-policy/policy-report.json'):
        shutil.copy2(PREVIOUS / relative, OUTPUT / relative)
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
                  changed_objects=['BootProgress.o', 'IOUserClient.cpo'], early_hud_without_scanout_ownership=True,
                  rpc_result_observed_after_real_dispatch=True, runtime_behavior_workarounds_added=False,
                  source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'), hardware_tested=False,
                  source_sha256={str((OUTPUT / relative).relative_to(DEVICE)): digest(OUTPUT / relative)
                                 for _, relative, _, _ in sources})
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    packer['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
                   prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image')
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
