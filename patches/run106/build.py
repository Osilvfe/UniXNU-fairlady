import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import sys


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json

CURRENT = DEVICE / 'out/current/run106'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run105/build/fairlady'
PATCHES = Path(__file__).resolve().parent
SDK = DEVICE / 'out/build-support/xnu-sdk'
BOOT = DEVICE / 'artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img'
BASE = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))
command, digest, IDENTITY = BASE['command'], BASE['digest'], BASE['IDENTITY']
UPSTREAM_SHA256 = '273b030afee897e48c30bc917c4df8a9c4d94a189d073ef80c0e0a15caef82ee'


def main():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite a Run106 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    BASE['ANALYSIS'] = ANALYSIS
    command.__globals__['ANALYSIS'] = ANALYSIS
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    for name in ('boot-progress', 'display', 'data', 'owner-policy', 'initial-var', 'adt'):
        shutil.copytree(PREVIOUS / name, OUTPUT / name, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a'))
    for name in ('kernel', 'keystore'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    console = OUTPUT / 'boot-progress/BootProgress.c'
    command('console-patch', ['git', 'apply', '--recount', '--unidiff-zero',
            '--directory=' + str(console.parent.relative_to(DEVICE)), str(PATCHES / 'console.patch')])
    upstream = PATCHES / 'upstream/NativeKeyStoreEvents.cpp'
    assert digest(upstream) == UPSTREAM_SHA256
    service = OUTPUT / 'keystore/NativeKeyStoreEvents.cpp'
    shutil.copy2(upstream, service)
    command('keystore-patch', ['git', 'apply', '--directory=' + str(service.parent.relative_to(DEVICE)),
            str(PATCHES / 'keystore-state.patch')])
    for name in ('RamKeyStorePolicy.cpp', 'RamKeyStorePolicy.h'):
        shutil.copy2(PATCHES / name, service.parent / name)
    objects = SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    for name, source, recipe, language, subsystem in (
        ('console', console, DEVICE / 'out/current/run105/analysis/console-compile-command.json', '-xc', 'osfmk'),
        ('keystore', service, SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('ram-policy', service.parent / 'RamKeyStorePolicy.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit')):
        arguments = load_json(recipe)
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(source.with_suffix('.o'))
        command(name + '-compile', arguments, objects / subsystem / 'DEVELOPMENT')
    console_archive = console.parent / 'libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(console_archive), str(console.with_suffix('.o')),
            str(DEVICE / 'out/build-support/run92/seeds/Entry.o'),
            str(DEVICE / 'out/current/run94/build/fairlady/display/LsdStorageProbe.o')])
    state_archive = service.parent / 'libAppleKeyStoreState.a'
    command('keystore-archive', ['xcrun', 'ar', 'rcs', str(state_archive), str(service.with_suffix('.o')),
            str(service.parent / 'RamKeyStorePolicy.o')])
    shutil.copy2(PREVIOUS / 'display/libNativeLegacyDisplay.late.a', OUTPUT / 'display/libNativeLegacyDisplay.late.a')
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_bytes((PREVIOUS / 'kernel/link.filelist').read_bytes())
    arguments = load_json(DEVICE / 'out/current/run105/analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for suffix, replacement in (('/boot-progress/libBootProgress.a', console_archive),
                                ('/keystore-events/libAppleKeyStoreState.a', state_archive),
                                ('/display/libNativeLegacyDisplay.late.a', OUTPUT / 'display/libNativeLegacyDisplay.late.a')):
        selected = [index for index, argument in enumerate(arguments) if argument.endswith(suffix)]
        assert len(selected) == 1, suffix
        arguments[selected[0]] = '-Wl,-force_load,' + str(replacement)
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in (console_archive, state_archive):
                reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute():
            reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    packer = OUTPUT / 'adt/build-image.py'
    packer.write_bytes((DEVICE / 'patches/run92/build-image.py').read_bytes())
    command('packer-patch', ['git', 'apply', '--directory=' + str(packer.parent.relative_to(DEVICE)),
            str(PATCHES / 'packer.patch')])
    sources = [path for path in OUTPUT.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py')]
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
                  changed_objects=['BootProgress.o', 'NativeKeyStoreEvents.o', 'RamKeyStorePolicy.o'],
                  upstream_revision='42ff83e08b2265fe741d4adaf084bebe003452ba', upstream_sha256=UPSTREAM_SHA256,
                  initial_var_entries=208, hud_rows=4, old_periodic_stack_pages_removed=True,
                  guarded_ram_only_state_compatibility=True, hardware_sep_available=False,
                  cryptographic_key_operations_available=False, setup_flags_added=False,
                  no_apple_userspace_instruction_fixups=True, display_archive_identical_to_run105=True,
                  source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources}, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    pack()


def pack():
    if BOOT.exists():
        raise ValueError('Refuse to overwrite a Run106 release')
    report = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == report['source_kernel_sha256']
    for name, expected in report['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        assert digest(Path(name)) == expected, name
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    packer = OUTPUT / 'adt/build-image.py'
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run106_pack'}
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    namespace['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
        prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
        owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=IDENTITY)
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
