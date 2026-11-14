import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
OUTPUT = DEVICE / 'out/run90-build/fairlady'
BASE = DEVICE / 'out/run69-build/fairlady/tree'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, directory=DEVICE):
    (ANALYSIS / f'{name}-command.json').write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / f'{name}.log').open('wb') as stream:
        subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    assert not (OUTPUT / 'kernel/kernel.macho').exists()
    os.environ.update(json.loads((DEVICE / 'out/run74-analysis/toolchain-environment.json').read_text()))
    for name, upstream, patch in (
        ('ufs-source', 'out/linux-controller/drivers/NativeUfs', 'ufs-persistent.patch'),
        ('ram-source', 'out/linux-controller/drivers/RamBlock', 'ram-dense-persistent.patch'),
        ('xnu-source/bsd/kern', 'out/run78-build/fairlady/xnu-source/bsd/kern', 'kern-exec-persistent.patch')):
        source_directory = OUTPUT / name
        if not source_directory.exists():
            if name.startswith('xnu'):
                source_directory.mkdir(parents=True)
                shutil.copyfile(DEVICE / upstream / 'kern_exec.c', source_directory / 'kern_exec.c')
            else:
                shutil.copytree(DEVICE / upstream, source_directory,
                                ignore=shutil.ignore_patterns('.git', 'AGENTS.md', 'tests', 'Test', '__pycache__'))
        arguments = ['git', 'apply', '--recount', '--directory=' + str(source_directory.relative_to(DEVICE)),
                     str(DEVICE / 'patches/run90' / patch)]
        reverse = arguments[:3] + ['--reverse', '--check'] + arguments[3:]
        if subprocess.run(reverse, cwd=DEVICE, capture_output=True).returncode:
            command(name.replace('/', '-') + '-patch', arguments)
        subprocess.run(reverse, cwd=DEVICE, check=True)
    for name in ('native-ufs', 'ram-block', 'boot-progress', 'kernel'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    directory = BASE / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT'
    definitions = ['-DXNU_FAIRLADY_PERSIST_DATA=1', '-I', str(DEVICE / 'drivers/PersistentData'),
                   '-I', str(OUTPUT / 'ram-source')]
    archives = {}
    for name, previous, source, old_archive in (
        ('ufs', 'out/run89-analysis/ufs-compile-command.json', 'ufs-source/NativeUfs.cpp',
         'out/run89-build/fairlady/native-ufs/libNativeUfs.a'),
        ('ram', 'out/run69-build/fairlady/tree/build/ram-block/compile-command.json', 'ram-source/NativeRamBlock.cpp',
         'out/run69-build/fairlady/tree/build/ram-block/libRamBlock.a'),
        ('console', 'out/run87-analysis/console-compile-command.json', 'boot-progress/BootProgress.c',
         'out/run89-build/fairlady/boot-progress/libBootProgress.a')):
        arguments = json.loads((DEVICE / previous).read_text())
        arguments = [value for value in arguments if value not in ('-DXNU_FAIRLADY_STORE_PROBE=1', '-DXNU_FAIRLADY_STORE_SCAN=1')]
        source_index, = [index for index, value in enumerate(arguments) if value.endswith(('.cpp', '.c'))]
        actual_source = DEVICE / 'drivers/BootProgress/BootProgress.c' if name == 'console' else OUTPUT / source
        arguments[source_index] = str(actual_source)
        target = OUTPUT / {'ufs': 'native-ufs/NativeUfs.o', 'ram': 'ram-block/NativeRamBlock.o',
                           'console': 'boot-progress/BootProgress.o'}[name]
        arguments[arguments.index('-o') + 1] = str(target)
        arguments += definitions
        compile_directory = directory.parents[1] / 'osfmk/DEVELOPMENT' if name == 'console' else directory
        command(name + '-compile', arguments, compile_directory)
        archive = target.parent / Path(old_archive).name
        original = DEVICE / old_archive
        command(name + '-archive-copy', ['cp', str(original), str(archive)])
        command(name + '-archive', ['xcrun', 'ar', 'rcs', str(archive), str(target)])
        archives[str(original)] = str(archive)
    arguments = json.loads((DEVICE / 'out/run78-analysis/kern-exec-compile-command.json').read_text())
    source_index, = [index for index, value in enumerate(arguments) if value.endswith('/kern_exec.c')]
    arguments[source_index] = str(OUTPUT / 'xnu-source/bsd/kern/kern_exec.c')
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kern_exec.o')
    arguments += definitions
    recipe = json.JSONDecoder().raw_decode((directory.parents[1] / 'bsd/DEVELOPMENT/kern_exec.o.json').read_text())[0]
    command('kern-exec-compile', arguments, recipe['directory'])
    link = json.loads((DEVICE / 'out/run89-analysis/kernel-link-command.json').read_text())
    objects = Path(link[link.index('-filelist') + 1]).read_text().splitlines()
    old_exec = str(DEVICE / 'out/run78-build/fairlady/kernel/kern_exec.o')
    assert objects.count(old_exec) == 1
    objects = [str(OUTPUT / 'kernel/kern_exec.o') if value == old_exec else value for value in objects]
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_text('\n'.join(objects) + '\n')
    link[link.index('-filelist') + 1] = str(filelist)
    reused = [Path(value) for value in objects]
    replaced = set()
    for index, value in enumerate(link):
        if value.startswith('-Wl,-force_load,'):
            path = value.split('-Wl,-force_load,', 1)[1]
            if path in archives:
                replaced.add(path)
                link[index] = '-Wl,-force_load,' + archives[path]
            else:
                reused.append(Path(path))
    assert replaced == set(archives)
    inputs = {str(path): digest(path) for path in reused}
    kernel = OUTPUT / 'kernel/kernel.macho'
    link[link.index('-o') + 1] = str(kernel)
    command('kernel-link', link, directory.parent.parent)
    assert inputs == {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    sources = list((OUTPUT / 'ufs-source').glob('*.h')) + list((OUTPUT / 'ram-source').glob('*.h'))
    sources += [OUTPUT / 'ufs-source/NativeUfs.cpp', OUTPUT / 'ram-source/NativeRamBlock.cpp',
                OUTPUT / 'xnu-source/bsd/kern/kern_exec.c', DEVICE / 'drivers/BootProgress/BootProgress.c',
                DEVICE / 'drivers/BootProgress/InitialVarSeed.h', DEVICE / 'drivers/BootProgress/PersistentVar.h',
                DEVICE / 'scripts/build-run40-source-prelink.py']
    sources += list((DEVICE / 'drivers/PersistentData').glob('*.h'))
    report = dict(full_source_kernel_relink=True, binary_patching=False, store_mode=2,
                  strict_persistent_data=True, unencrypted=True, first_lba_4k=0x762bafe,
                  blocks_4k=8194, automatic_reset=False, root_image_unchanged=True,
                  ram_seed_unchanged=True, owned_memory_bytes=536870912, hud_rows=14,
                  initial_var_completion_marker=True, ufs_ram_console_exec_recompiled=True,
                  display_archive_reused=True, userspace_services_unchanged=True,
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources},
                  source_kernel_sha256=digest(kernel), reused_inputs_revalidated=True, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
