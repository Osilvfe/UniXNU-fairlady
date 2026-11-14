import json
import os
from pathlib import Path
import runpy
import shutil
import sys


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json

CURRENT = DEVICE / 'out/current/run107'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run106/build/fairlady'
PATCHES = Path(__file__).resolve().parent
SDK = DEVICE / 'out/build-support/xnu-sdk'
BOOT = DEVICE / 'artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img'
BASE = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))
command, digest, IDENTITY = BASE['command'], BASE['digest'], BASE['IDENTITY']


def main():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite a Run107 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    command.__globals__['ANALYSIS'] = ANALYSIS
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    for name in ('boot-progress', 'display', 'data', 'owner-policy', 'initial-var', 'adt', 'keystore'):
        shutil.copytree(PREVIOUS / name, OUTPUT / name, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a'))
    for name in ('kernel', 'input/upstream'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    for folder, patch in (('boot-progress', 'console.patch'), ('display', 'quiet-probe.patch'), ('adt', 'packer.patch')):
        command(folder + '-patch', ['git', 'apply', '--directory=' + str((OUTPUT / folder).relative_to(DEVICE)),
                str(PATCHES / patch)])
    for name in ('FairladyButtons.cpp', 'InputStart.cpp', 'SpmiV8.h', 'PaganiPeripherals.h'):
        shutil.copy2(PATCHES / name, OUTPUT / 'input' / name)
    for name in ('Buttons.h', 'Reports.h'):
        shutil.copy2(PATCHES / 'upstream' / name, OUTPUT / 'input/upstream' / name)
    abi = runpy.run_path(str(PATCHES / 'hid-abi.py'))
    abi['prepare']()
    objects = SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    recipes = (
        ('console', OUTPUT / 'boot-progress/BootProgress.c', DEVICE / 'out/current/run106/analysis/console-compile-command.json', '-xc', 'osfmk'),
        ('probe', OUTPUT / 'display/UiProcessProbe.c', DEVICE / 'out/current/run103/analysis/probe-compile-command.json', '-xc', 'osfmk'),
        ('buttons', OUTPUT / 'input/FairladyButtons.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('input-start', OUTPUT / 'input/InputStart.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'))
    for name, source, recipe, language, subsystem in recipes:
        arguments = load_json(recipe)
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(source.with_suffix('.o'))
        if subsystem == 'iokit': arguments += ['-I' + str(OUTPUT / 'input')]
        command(name + '-compile', arguments, objects / subsystem / 'DEVELOPMENT')
    abi['finish']()
    late = OUTPUT / 'input/FairladyButtons.late.o'
    command('buttons-late', ['llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
        '--globalize-symbol=__GLOBAL__sub_I_FairladyButtons.cpp', str(OUTPUT / 'input/FairladyButtons.o'), str(late)])
    input_archive = OUTPUT / 'input/libFairladyInput.a'
    command('input-archive', ['xcrun', 'ar', 'rcs', str(input_archive), str(late),
        str(OUTPUT / 'input/InputStart.o'), str(OUTPUT / 'input/hid-original-bindings.o')])
    console_archive = OUTPUT / 'boot-progress/libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(console_archive), str(OUTPUT / 'boot-progress/BootProgress.o'),
        str(DEVICE / 'out/build-support/run92/seeds/Entry.o'),
        str(DEVICE / 'out/current/run94/build/fairlady/display/LsdStorageProbe.o')])
    display = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    shutil.copy2(PREVIOUS / 'display/libNativeLegacyDisplay.late.a', display)
    command('display-archive', ['xcrun', 'ar', 'rcs', str(display), str(OUTPUT / 'display/UiProcessProbe.o')])
    keystore = OUTPUT / 'keystore/libAppleKeyStoreState.a'
    shutil.copy2(PREVIOUS / 'keystore/libAppleKeyStoreState.a', keystore)
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_bytes((PREVIOUS / 'kernel/link.filelist').read_bytes())
    arguments = load_json(DEVICE / 'out/current/run106/analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for folder, name in (('boot-progress', 'libBootProgress.a'), ('display', 'libNativeLegacyDisplay.late.a'), ('keystore', 'libAppleKeyStoreState.a')):
        before = '-Wl,-force_load,' + str(PREVIOUS / folder / name)
        assert arguments.count(before) == 1
        arguments[arguments.index(before)] = '-Wl,-force_load,' + str(OUTPUT / folder / name)
    arguments.append('-Wl,-force_load,' + str(input_archive))
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in (console_archive, input_archive, display): reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute(): reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = [path for path in OUTPUT.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py', '.S')]
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
        changed_objects=['BootProgress.o', 'UiProcessProbe.o', 'FairladyButtons.o', 'InputStart.o'],
        added_original_components=['com.apple.iokit.IOHIDFamily'],
        added_codeless_components=['com.apple.iokit.IOHIDEventDriver'],
        initial_var_entries=208, hud_rows=4, old_wait_stack_and_storage_workers_not_started=True,
        pmic_register_configuration_writes=False, touchscreen_enabled=False, gpu_acceleration_enabled=False,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources}, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    pack()


def pack():
    if BOOT.exists(): raise ValueError('Refuse to overwrite a Run107 release')
    report = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == report['source_kernel_sha256']
    for name, expected in report['source_sha256'].items(): assert digest(DEVICE / name) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items(): assert digest(Path(name)) == expected, name
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    packer = OUTPUT / 'adt/build-image.py'
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run107_pack'}
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    namespace['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
        prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
        owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=IDENTITY)
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
