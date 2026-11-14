import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run185'
PREVIOUS = DEVICE / 'out/current/run184'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
USER = CURRENT / 'user'
BOOT = DEVICE / 'artifacts/current/run185/UniXNU-fairlady-run185-iosurface-lock-boot.img'
SDK_OBJECTS = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, cwd=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def prepare():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite Run185 release')
    CURRENT.mkdir(parents=True, exist_ok=True)
    ANALYSIS.mkdir(exist_ok=True)
    (OUTPUT / 'kernel').mkdir(parents=True, exist_ok=True)
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    os.environ['TMPDIR'] = str(CURRENT)
    before = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    assert digest(PREVIOUS / 'build/fairlady/kernel/kernel.macho') == before['source_kernel_sha256']
    for name, expected in before['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    assert digest(DEVICE / 'artifacts/current/run184/UniXNU-fairlady-run184-iosurface-access-boot.img') == '07b2bf4127be7e279c1560923aa2f19dc0e4dcef7aca0b5b7b819ced8fdd7797'
    for folder in ('adt', 'owner-policy', 'data', 'initial-var', 'boot-progress', 'gpu'):
        shutil.copytree(PREVIOUS / 'build/fairlady' / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for source in PATCHES.iterdir():
        if source.suffix in ('.cpp', '.c', '.h') and not source.name.endswith('-test.cpp') and source.name != 'gpu-probe.c':
            shutil.copy2(source, OUTPUT / 'gpu' / source.name)
    iokit = OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp'
    iokit.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(DEVICE / 'out/current/run184/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp', iokit)
    command('surface-traps', ['git', 'apply', '--directory=' + str(iokit.parent.relative_to(DEVICE)),
                              str(PATCHES / 'surface-traps.patch')])
    bsd = OUTPUT / 'xnu-source/osfmk/arm64/bsd_arm64.c'
    bsd.parent.mkdir(parents=True, exist_ok=True)
    original = DEVICE / 'out/build-support/xnu-sdk/.cache/xnu-work/osfmk/arm64/bsd_arm64.c'
    assert digest(original) == 'bd913fdd3d4fde904ee0fc9b7c2ba4ed7ea5fa2e1687c67a7acc9a159b2a2cde'
    shutil.copy2(original, bsd)
    command('mach-trap-gate', ['git', 'apply', '--directory=' + str(bsd.parent.relative_to(DEVICE)),
                              str(PATCHES / 'mach-trap-gate.patch')])
    native = OUTPUT / 'native-ufs/source'
    shutil.copytree(DEVICE / 'out/current/run160/build/fairlady/native-ufs/source', native, dirs_exist_ok=True)
    shutil.copy2(PATCHES / 'RootCommands.h', native / 'RootCommands.h')
    console = OUTPUT / 'boot-progress/BootProgress.c'
    console.write_bytes(console.read_bytes().replace(b'RUN184', b'RUN185'))
    assert console.read_bytes() == (DEVICE / 'out/current/run178/build/fairlady/boot-progress/BootProgress.c').read_bytes().replace(b'RUN178', b'RUN185')
    runpy.run_path(str(PATCHES / 'build-user.py'))['main']()
    return before


def compile_objects():
    records = []
    for name, filename, recipe_name, language, subsystem in (
        ('gmu-memory', 'gpu/GmuMemory.cpp', 'gmu-memory', '-xc++', 'iokit'),
        ('gmu-boot', 'gpu/GmuBoot.cpp', 'gmu-boot', '-xc++', 'iokit'),
        ('gpu-user', 'gpu/GpuUser.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('gpu-start', 'gpu/GpuStart.cpp', 'gpu-start', '-xc++', 'iokit'),
        ('gpu-probe-launch', 'gpu/GpuProbeLaunch.c', 'gpu-probe-launch', '-xc', 'bsd'),
        ('task-import', 'gpu/GpuTaskImport.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('console', 'boot-progress/BootProgress.c', 'console', '-xc', 'osfmk'),
        ('userclient', 'xnu-source/iokit/Kernel/IOUserClient.cpp', 'userclient', '-xc++', 'iokit')):
        recipe = next(DEVICE / 'out/current' / run / 'analysis' / (recipe_name + '-compile-command.json')
                      for run in ('run181', 'run180')
                      if (DEVICE / 'out/current' / run / 'analysis' / (recipe_name + '-compile-command.json')).exists())
        arguments = json.loads(recipe.read_text())
        source = OUTPUT / filename
        arguments[arguments.index(language) + 1] = str(source)
        target = OUTPUT / 'kernel/IOUserClient.cpo' if name == 'userclient' else source.with_suffix('.o')
        arguments[arguments.index('-o') + 1] = str(target)
        cleaned = []
        index = 0
        while index < len(arguments):
            if arguments[index] in ('-MD', '-MMD'):
                index += 1
            elif arguments[index] == '-MF':
                index += 2
            else:
                cleaned.append(arguments[index])
                index += 1
        arguments = cleaned
        arguments[1:1] = ['-I' + str(USER), '-I' + str(OUTPUT / 'gpu'), '-I' + str(OUTPUT / 'boot-progress')]
        for index, argument in enumerate(arguments):
            if index and arguments[index - 1] == '-include' and Path(argument).name == 'GmuMemoryAccess.h':
                arguments[index] = str(OUTPUT / 'gpu/GmuMemoryAccess.h')
        dependency = ANALYSIS / (name + '-dependencies.d')
        arguments += ['-MMD', '-MF', str(dependency)]
        command(name + '-compile', arguments, SDK_OBJECTS / subsystem / 'DEVELOPMENT')
        for path in dependency.read_text().replace('\\\n', ' ').split()[1:]:
            if '/build/fairlady/gpu/' in path:
                assert path.startswith(str(OUTPUT / 'gpu') + '/'), path
            if Path(path).name in ('ProbeIdentity.generated.h', 'GpuAddon.generated.h'):
                assert path.startswith(str(USER) + '/'), path
        records.append(target)
    for name, source, target, recipe, subsystem in (
        ('mach-syscall', OUTPUT / 'xnu-source/osfmk/arm64/bsd_arm64.c', OUTPUT / 'kernel/bsd_arm64.o',
         SDK_OBJECTS / 'osfmk/DEVELOPMENT/bsd_arm64.o.json', 'osfmk'),
        ('ufs', OUTPUT / 'native-ufs/source/NativeUfs.cpp', OUTPUT / 'native-ufs/NativeUfs.o',
         DEVICE / 'out/current/run160/analysis/ufs-compile-command.json', 'iokit')):
        original = json.JSONDecoder().raw_decode(recipe.read_text().lstrip())[0]
        arguments = original['arguments'] if isinstance(original, dict) else original
        arguments = [argument.replace(str(DEVICE / 'out/run69-build/fairlady/tree'), str(DEVICE / 'out/build-support/xnu-sdk'))
                     .replace(str(DEVICE / 'out/current/run160/build/fairlady/native-ufs'), str(OUTPUT / 'native-ufs')) for argument in arguments]
        cleaned = []
        index = 0
        while index < len(arguments):
            if arguments[index] in ('-MD', '-MMD'): index += 1
            elif arguments[index] == '-MF': index += 2
            else: cleaned.append(arguments[index]); index += 1
        arguments = cleaned
        language = '-xc' if name == 'mach-syscall' else '-xc++'
        arguments[1:1] = ['-I' + str(OUTPUT / 'gpu')]
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(target)
        arguments += ['-MMD', '-MF', str(ANALYSIS / (name + '-dependencies.d'))]
        command(name + '-compile', arguments, SDK_OBJECTS / subsystem / 'DEVELOPMENT')
        records.append(target)
    return records


def main():
    before = prepare()
    frozen = {str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
              if path.is_file() and path.suffix in ('.py', '.cpp', '.c', '.h', '.patch', '.inc')}
    records = compile_objects()
    if '--compile-only' in sys.argv:
        return
    runpy.run_path(str(PATCHES / 'test.py'))['main']()
    for name, expected in frozen.items():
        assert digest(DEVICE / name) == expected, name
    (ANALYSIS / 'source-freeze.json').write_text(json.dumps(frozen, indent=2) + '\n')
    archives = []
    for folder, name in (('gpu', 'libFairladyGpu.a'), ('boot-progress', 'libBootProgress.a')):
        target = OUTPUT / folder / name
        shutil.copy2(PREVIOUS / 'build/fairlady' / folder / name, target)
        command(folder + '-archive', ['xcrun', 'ar', 'rcs', str(target)] +
                [str(path) for path in records if path.parent == target.parent])
        archives.append(target)
    target = OUTPUT / 'native-ufs/libNativeUfs.a'
    shutil.copy2(DEVICE / 'out/current/run160/build/fairlady/native-ufs/libNativeUfs.a', target)
    command('ufs-archive', ['xcrun', 'ar', 'rcs', str(target), str(OUTPUT / 'native-ufs/NativeUfs.o')])
    archives.append(target)
    filelist = OUTPUT / 'kernel/link.filelist'
    link_text = (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text()
    old_client = str(PREVIOUS / 'build/fairlady/kernel/IOUserClient.cpo')
    assert link_text.splitlines().count(old_client) == 1
    old_bsd = str(SDK_OBJECTS / 'osfmk/DEVELOPMENT/bsd_arm64.o')
    assert link_text.splitlines().count(old_bsd) == 1
    filelist.write_text(link_text.replace(old_client, str(OUTPUT / 'kernel/IOUserClient.cpo')).replace(old_bsd, str(OUTPUT / 'kernel/bsd_arm64.o')))
    arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for target in archives:
        baseline = DEVICE / 'out/current/run160/build/fairlady' if target.parent.name == 'native-ufs' else PREVIOUS / 'build/fairlady'
        old = '-Wl,-force_load,' + str(baseline / target.relative_to(OUTPUT))
        assert arguments.count(old) == 1
        arguments[arguments.index(old)] = '-Wl,-force_load,' + str(target)
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in archives:
                reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute():
            reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, SDK_OBJECTS)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = dict(before['source_sha256'])
    sources.update({str(path.relative_to(DEVICE)): digest(path) for folder in (OUTPUT, USER)
                    for path in folder.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py', '.S', '.inc', '.patch')})
    sources.update(frozen)
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
        changed_objects=[path.name for path in records], baseline_manifest='out/current/run184/analysis/source-build.json',
        baseline_manifest_sha256=digest(PREVIOUS / 'analysis/source-build.json'),
        persistent_own_task_iosurface_import_enabled=True, imported_physical_pages_individually_mapped=True,
        dual_context_tlb_sync_preserved=True, fence_page_private_not_in_surface=True,
        physical_cache_clean_invalidate_before_and_after_dma=True,
        original_private_bo_path_preserved=True, exact_root_probe_iokit_grant_preserved=True,
        iosurface_grant_exact_provider_client_type_current_task_and_signed_identity=True,
        required_entitlements_and_other_services_unchanged=True,
        actual_iosurface_method_status_returned_to_probe=True,
        mach100_grant_only_signed_probe_owned_surface_lock_unlock=True,
        no_other_mach_trap_or_iokit_client_policy_changed=True,
        ufs_read_deadline_seconds=30, ufs_no_retry_reset_or_quarantine_relaxation=True,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'), source_sha256=sources,
        cpu_framebuffer_and_touch_unchanged=True, panic_canvas_reverted=True,
        physical_disk_write_enabled=False, renderer_enabled=False, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run185_pack'}
    packer = OUTPUT / 'adt/build-image.py'
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    namespace['TRUST'] = USER / 'owner-trust.bundle'
    namespace['TRUST_SHA256'] = digest(namespace['TRUST'])
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    identity = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))['IDENTITY']
    namespace['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
        prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
        owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=identity)
    for name, expected in sources.items():
        assert digest(DEVICE / name) == expected, name
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')
    runpy.run_path(str(PATCHES / 'verify.py'))['main']()
    print(str(BOOT), flush=True)


if __name__ == '__main__':
    main()
