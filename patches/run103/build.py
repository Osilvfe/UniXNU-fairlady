import json
import os
from pathlib import Path
import runpy
import shutil
import sys


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json

BASE = runpy.run_path(str(DEVICE / 'patches/run95/build.py'))
CURRENT = DEVICE / 'out/current/run103'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run102/build/fairlady'
BOOT = DEVICE / 'artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img'
SDK = DEVICE / 'out/build-support/xnu-sdk'
digest = BASE['digest']
IDENTITY = {'chip_id': 0x8850, 'unique_chip_id': 0x1570000000000001}


def command(name, arguments, directory=DEVICE):
    import subprocess
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def main():
    if (OUTPUT / 'kernel/kernel.macho').exists() or BOOT.exists():
        raise ValueError('Refuse to overwrite a Run103 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    for name in ('boot-progress', 'kernel', 'display', 'data', 'owner-policy'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    for relative in ('data/ram-data.img', 'data/ram-data.json', 'owner-policy/policy-report.json'):
        shutil.copy2(PREVIOUS / relative, OUTPUT / relative)
    console = OUTPUT / 'boot-progress/BootProgress.c'
    shutil.copy2(PREVIOUS / 'boot-progress/BootProgress.c', console)
    for header in (PREVIOUS / 'boot-progress').glob('*.h'):
        shutil.copy2(header, console.parent / header.name)
    command('console-patch', ['git', 'apply', '--recount', '--unidiff-zero',
            '--directory=' + str(console.parent.relative_to(DEVICE)), str(DEVICE / 'patches/run103/console.patch')])
    probe = OUTPUT / 'display/UiProcessProbe.c'
    shutil.copy2(DEVICE / 'drivers/Display/UiProcessProbe.c', probe)
    adapter = OUTPUT / 'display/FairladyDisplay.cpp'
    shutil.copy2(DEVICE / 'drivers/Display/FairladyDisplay.cpp', adapter)
    for name in ('DisplayTrace.h', 'SwapPathTrace.h'):
        shutil.copy2(DEVICE / 'drivers/Display' / name, adapter.parent / name)
    wire = OUTPUT / 'display/Native17Wire.cpp'
    shutil.copy2(DEVICE / 'patches/run103/Native17Wire.cpp', wire)
    objects = SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    for name, source, recipe in (
            ('console', console, DEVICE / 'out/current/run102/analysis/console-compile-command.json'),
            ('probe', probe, DEVICE / 'out/current/run94/analysis/probe-compile-command.json'),
            ('adapter', adapter, SDK / 'build/native-legacy-display/fairlady-compile-command.json'),
            ('wire', wire, DEVICE / 'out/build-support/run92/recipes/native17-display-compile-command.json')):
        arguments = load_json(recipe)
        language = '-xc' if name in ('console', 'probe') else '-xc++'
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(source.with_suffix('.o'))
        if name == 'adapter':
            arguments += ['-I' + str(DEVICE / 'drivers/Display')]
            control = list(arguments)
            control[control.index('-o') + 1] = str(adapter.with_name('FairladyDisplay.control.o'))
            command('adapter-control-compile', control, objects / 'iokit/DEVELOPMENT')
        arguments += ['-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1', '-DXNU_FAIRLADY_UI_CHRONO_CHAIN=1', '-DXNU_FAIRLADY_UI_MACH_PEER=1',
                      '-DXNU_FAIRLADY_UI_REPLY_PEER=1', '-DXNU_FAIRLADY_SWAP_PATH=1']
        subsystem = 'osfmk' if name in ('console', 'probe') else 'iokit'
        command(name + '-compile', arguments, objects / subsystem / 'DEVELOPMENT')
    archive = console.parent / 'libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(archive), str(console.with_suffix('.o')),
            str(DEVICE / 'out/build-support/run92/seeds/Entry.o'),
            str(DEVICE / 'out/current/run94/build/fairlady/display/LsdStorageProbe.o')])
    old_display = PREVIOUS / 'display/libNativeLegacyDisplay.late.a'
    display = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    shutil.copy2(old_display, display)
    command('display-archive', ['xcrun', 'ar', 'rcs', str(display), str(probe.with_suffix('.o')),
            str(adapter.with_suffix('.o')), str(wire.with_suffix('.o'))])
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_bytes((PREVIOUS / 'kernel/link.filelist').read_bytes())
    arguments = load_json(DEVICE / 'out/current/run102/analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for old, new in ((PREVIOUS / 'boot-progress/libBootProgress.a', archive), (old_display, display)):
        value = '-Wl,-force_load,' + str(old)
        assert arguments.count(value) == 1
        arguments[arguments.index(value)] = '-Wl,-force_load,' + str(new)
    reused = set(filelist.read_text().splitlines())
    for value in arguments:
        if value.startswith('-Wl,-force_load,'):
            path = value.split('-Wl,-force_load,', 1)[1]
            if Path(path) not in (archive, display):
                reused.add(path)
        elif value.endswith(('.o', '.a')) and Path(value).is_absolute():
            reused.add(value)
    hashes = {path: digest(Path(path)) for path in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {path: digest(Path(path)) for path in hashes}
    frozen_adt = OUTPUT / 'adt'
    frozen_adt.mkdir()
    adt_sources = [DEVICE / 'scripts/make-fairlady-adt.py', DEVICE / 'patches/run92/build-image.py']
    for source in adt_sources:
        shutil.copy2(source, frozen_adt / source.name)
    sources = [console, probe, adapter, wire, *adapter.parent.glob('*.h'), *console.parent.glob('*.h'), *frozen_adt.glob('*.py')]
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
                  changed_objects=['BootProgress.o', 'UiProcessProbe.o', 'FairladyDisplay.o', 'Native17Wire.o'],
                  display_roles=['SpringBoard', 'chronod', 'liveactivitiesd'],
                  frames_per_thread=16, frozen_snapshot_passes=4, hud_rows=14,
                  platform_identity=IDENTITY, identity_seed_origin='existing manifest development ECID; not a measured hardware identifier',
                  requested_owned_memory_bytes=4 * 1024**3, logical_ram_data_bytes=1024**3,
                  mach_peer_observation=True, native_special_reply_peer=True, native17_swap_path_observation=True, no_runtime_workarounds_added=True, hardware_tested=False,
                  source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources})
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    packer['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
                   prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
                   owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=IDENTITY)
    for source in adt_sources:
        assert digest(source) == digest(frozen_adt / source.name)
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
