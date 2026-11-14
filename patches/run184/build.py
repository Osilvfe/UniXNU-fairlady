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
CURRENT = DEVICE / 'out/current/run184'
PREVIOUS = DEVICE / 'out/current/run183'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
USER = CURRENT / 'user'
BOOT = DEVICE / 'artifacts/current/run184/UniXNU-fairlady-run184-iosurface-access-boot.img'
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
        raise ValueError('Refuse to overwrite Run184 release')
    CURRENT.mkdir(parents=True, exist_ok=True)
    ANALYSIS.mkdir(exist_ok=True)
    (OUTPUT / 'kernel').mkdir(parents=True, exist_ok=True)
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    os.environ['TMPDIR'] = str(CURRENT)
    before = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    assert digest(PREVIOUS / 'build/fairlady/kernel/kernel.macho') == before['source_kernel_sha256']
    for name, expected in before['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    assert digest(DEVICE / 'artifacts/current/run183/UniXNU-fairlady-run183-iosurface-import-boot.img') == '65910f3cf3b9ac0044e877d4bc7a7cd86d2b76f69bd4db738fa7f9627c65182c'
    for folder in ('adt', 'owner-policy', 'data', 'initial-var', 'boot-progress', 'gpu'):
        shutil.copytree(PREVIOUS / 'build/fairlady' / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for source in PATCHES.iterdir():
        if source.suffix in ('.cpp', '.c', '.h') and not source.name.endswith('-test.cpp') and source.name != 'gpu-probe.c':
            shutil.copy2(source, OUTPUT / 'gpu' / source.name)
    iokit = OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp'
    iokit.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(DEVICE / 'out/current/run181/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp', iokit)
    command('surface-access', ['git', 'apply', '--directory=' + str(iokit.parent.relative_to(DEVICE)),
                               str(PATCHES / 'surface-access.patch')])
    console = OUTPUT / 'boot-progress/BootProgress.c'
    console.write_bytes(console.read_bytes().replace(b'RUN183', b'RUN184'))
    assert console.read_bytes() == (DEVICE / 'out/current/run178/build/fairlady/boot-progress/BootProgress.c').read_bytes().replace(b'RUN178', b'RUN184')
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
    filelist = OUTPUT / 'kernel/link.filelist'
    link_text = (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text()
    old_client = str(DEVICE / 'out/current/run181/build/fairlady/kernel/IOUserClient.cpo')
    assert link_text.splitlines().count(old_client) == 1
    filelist.write_text(link_text.replace(old_client, str(OUTPUT / 'kernel/IOUserClient.cpo')))
    arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for target in archives:
        old = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady' / target.relative_to(OUTPUT))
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
        changed_objects=[path.name for path in records], baseline_manifest='out/current/run183/analysis/source-build.json',
        baseline_manifest_sha256=digest(PREVIOUS / 'analysis/source-build.json'),
        persistent_own_task_iosurface_import_enabled=True, imported_physical_pages_individually_mapped=True,
        dual_context_tlb_sync_preserved=True, fence_page_private_not_in_surface=True,
        physical_cache_clean_invalidate_before_and_after_dma=True,
        original_private_bo_path_preserved=True, exact_root_probe_iokit_grant_preserved=True,
        iosurface_grant_exact_provider_client_type_current_task_and_signed_identity=True,
        required_entitlements_and_other_services_unchanged=True,
        actual_iosurface_method_status_returned_to_probe=True,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'), source_sha256=sources,
        cpu_framebuffer_and_touch_unchanged=True, panic_canvas_reverted=True,
        physical_disk_write_enabled=False, renderer_enabled=False, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run184_pack'}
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
