import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run181'
PREVIOUS = DEVICE / 'out/current/run180'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
BOOT = DEVICE / 'artifacts/current/run181/UniXNU-fairlady-run181-gpu-open-boot.img'
SDK_OBJECTS = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, cwd=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def main():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite Run181 release')
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    CURRENT.mkdir(parents=True, exist_ok=True)
    os.environ['TMPDIR'] = str(CURRENT)
    ANALYSIS.mkdir(exist_ok=True)
    (OUTPUT / 'kernel').mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    assert digest(DEVICE / 'artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img') == 'bb7ee3ecdc40aafd5a093b6d23767139b45870d2ecffa12ba9c19fe55bf98fee'
    before = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    assert digest(PREVIOUS / 'build/fairlady/kernel/kernel.macho') == before['source_kernel_sha256']
    for name, expected in before['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    frozen = {str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.iterdir()
              if path.suffix in ('.py', '.patch')}
    (ANALYSIS / 'source-freeze.json').write_text(json.dumps(frozen, indent=2) + '\n')
    for folder in ('adt', 'owner-policy', 'data', 'initial-var', 'boot-progress', 'gpu'):
        shutil.copytree(PREVIOUS / 'build/fairlady' / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    console = OUTPUT / 'boot-progress/BootProgress.c'
    command('panic-rollback', ['git', 'apply', '--directory=' + str(console.parent.relative_to(DEVICE)),
                             str(PATCHES / 'panic-rollback.patch')])
    original = DEVICE / 'out/current/run178/build/fairlady/boot-progress/BootProgress.c'
    assert console.read_bytes() == original.read_bytes().replace(b'RUN178', b'RUN181')
    command('gpu-open', ['git', 'apply', '--directory=' + str((OUTPUT / 'gpu').relative_to(DEVICE)),
                        str(PATCHES / 'gpu-open.patch')])
    iokit = OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp'
    iokit.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(DEVICE / 'out/current/run93/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp', iokit)
    command('iokit-open', ['git', 'apply', '--directory=' + str(iokit.parent.relative_to(DEVICE)),
                          str(PATCHES / 'iokit-open.patch')])
    runpy.run_path(str(PATCHES / 'test.py'))['main']()
    for name, source, recipe, language, subsystem, target in (
            ('gpu-user', OUTPUT / 'gpu/GpuUser.cpp', PREVIOUS / 'analysis/gpu-user-compile-command.json', '-xc++', 'iokit', OUTPUT / 'gpu/GpuUser.o'),
            ('gpu-start', OUTPUT / 'gpu/GpuStart.cpp', PREVIOUS / 'analysis/gpu-start-compile-command.json', '-xc++', 'iokit', OUTPUT / 'gpu/GpuStart.o'),
            ('gpu-probe-launch', OUTPUT / 'gpu/GpuProbeLaunch.c', PREVIOUS / 'analysis/gpu-probe-launch-compile-command.json', '-xc', 'bsd', OUTPUT / 'gpu/GpuProbeLaunch.o'),
            ('userclient', iokit, DEVICE / 'out/current/run93/analysis/userclient-compile-command.json', '-xc++', 'iokit', OUTPUT / 'kernel/IOUserClient.cpo')):
        arguments = json.loads(recipe.read_text())
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(target)
        arguments[1:1] = ['-I' + str(OUTPUT / 'gpu'), '-I' + str(console.parent), '-I' + str(PREVIOUS / 'user')]
        for index, argument in enumerate(arguments):
            if index and arguments[index - 1] == '-include' and Path(argument).name == 'GmuMemoryAccess.h':
                arguments[index] = str(OUTPUT / 'gpu/GmuMemoryAccess.h')
        dependency = str(ANALYSIS / (name + '-dependencies.d'))
        if '-MF' in arguments:
            arguments[arguments.index('-MF') + 1] = dependency
        else:
            arguments += ['-MMD', '-MF', dependency]
        command(name + '-compile', arguments, SDK_OBJECTS / subsystem / 'DEVELOPMENT')
    gpu_archive = OUTPUT / 'gpu/libFairladyGpu.a'
    shutil.copy2(PREVIOUS / 'build/fairlady/gpu/libFairladyGpu.a', gpu_archive)
    command('gpu-archive', ['xcrun', 'ar', 'rcs', str(gpu_archive)] +
            [str(OUTPUT / 'gpu' / name) for name in ('GpuUser.o', 'GpuStart.o', 'GpuProbeLaunch.o')])
    arguments = json.loads((PREVIOUS / 'analysis/console-compile-command.json').read_text())
    arguments[arguments.index('-xc') + 1] = str(console)
    arguments[arguments.index('-o') + 1] = str(console.with_suffix('.o'))
    arguments[1:1] = ['-I' + str(console.parent)]
    arguments[arguments.index('-MF') + 1] = str(ANALYSIS / 'console-dependencies.d')
    command('console-compile', arguments, SDK_OBJECTS / 'osfmk/DEVELOPMENT')
    archive = console.parent / 'libBootProgress.a'
    shutil.copy2(PREVIOUS / 'build/fairlady/boot-progress/libBootProgress.a', archive)
    command('console-archive', ['xcrun', 'ar', 'rcs', str(archive), str(console.with_suffix('.o'))])
    filelist = OUTPUT / 'kernel/link.filelist'
    old_client = str(DEVICE / 'out/current/run93/build/fairlady/kernel/IOUserClient.cpo')
    link_text = (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text()
    assert link_text.splitlines().count(old_client) == 1
    filelist.write_text(link_text.replace(old_client, str(OUTPUT / 'kernel/IOUserClient.cpo')))
    arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    old = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady/boot-progress/libBootProgress.a')
    assert arguments.count(old) == 1
    arguments[arguments.index(old)] = '-Wl,-force_load,' + str(archive)
    old_gpu = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady/gpu/libFairladyGpu.a')
    assert arguments.count(old_gpu) == 1
    arguments[arguments.index(old_gpu)] = '-Wl,-force_load,' + str(gpu_archive)
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in (archive, gpu_archive):
                reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute():
            reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, SDK_OBJECTS)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = dict(before['source_sha256'])
    sources.update({str(path.relative_to(DEVICE)): digest(path) for path in OUTPUT.rglob('*')
                    if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py', '.S', '.inc', '.patch')})
    sources.update(frozen)
    report = dict(full_source_kernel_relink=True, binary_patching=False,
        changed_objects=['BootProgress.o', 'GpuUser.o', 'GpuStart.o', 'GpuProbeLaunch.o', 'IOUserClient.cpo'], build='21H461',
        baseline_manifest=str((PREVIOUS / 'analysis/source-build.json').relative_to(DEVICE)),
        baseline_manifest_sha256=digest(PREVIOUS / 'analysis/source-build.json'),
        panic_canvas_reverted=True, panic_source_run178_except_banner=True,
        signed_probe_trust_addon_and_exec_alias_unchanged=True,
        gpu_open_grant_exact_service_type_current_task_root_pid_uniqueid_vnode_and_cdhash=True,
        gpu_open_grant_does_not_affect_other_services_or_set_properties=True,
        physical_disk_write_enabled=False, hardware_tested=False,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'), source_sha256=sources)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run181_pack'}
    packer = OUTPUT / 'adt/build-image.py'
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    namespace['TRUST'] = PREVIOUS / 'user/owner-trust.bundle'
    namespace['TRUST_SHA256'] = digest(namespace['TRUST'])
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
