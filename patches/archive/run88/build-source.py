import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run88-analysis'
OUTPUT = DEVICE / 'out/run88-build/fairlady'
BASE = DEVICE / 'out/run69-build/fairlady/tree'
UPSTREAM = DEVICE / 'out/linux-controller/drivers/NativeUfs'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, directory=DEVICE):
    (ANALYSIS / f'{name}-command.json').write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / f'{name}.log').open('wb') as stream:
        subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    assert not (OUTPUT / 'kernel/kernel.macho').exists()
    os.environ.update(json.loads((DEVICE / 'out/run74-analysis/toolchain-environment.json').read_text()))
    source = OUTPUT / 'ufs-source'
    if not source.exists():
        shutil.copytree(UPSTREAM, source, ignore=shutil.ignore_patterns('.git', 'tests', '__pycache__'))
    applied = subprocess.run(['git', 'apply', '--recount', '--reverse', '--check',
                              '--directory=' + str(source.relative_to(DEVICE)),
                              str(DEVICE / 'patches/run88/read-only-store.patch')],
                             cwd=DEVICE, capture_output=True).returncode == 0
    if not applied:
        command('ufs-source-patch', ['git', 'apply', '--recount',
                '--directory=' + str(source.relative_to(DEVICE)), str(DEVICE / 'patches/run88/read-only-store.patch')])
    subprocess.run(['git', 'apply', '--recount', '--reverse', '--check',
                    '--directory=' + str(source.relative_to(DEVICE)),
                    str(DEVICE / 'patches/run88/read-only-store.patch')], cwd=DEVICE, check=True)
    assert '#include "StoreProbeImpl.h"' in (source / 'NativeUfs.cpp').read_text()
    for name in ('native-ufs', 'boot-progress', 'kernel'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    record = json.loads((BASE / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT/IOPlatformExpert.cpo.json').read_text().strip().rstrip(','))
    arguments = record['arguments']
    compile_command = []
    index = 0
    while index < len(arguments):
        value = arguments[index]
        if value == record['file']:
            compile_command.append(str(source / 'NativeUfs.cpp'))
        elif value == '-o':
            compile_command.extend(['-o', str(OUTPUT / 'native-ufs/NativeUfs.o')])
            index += 1
        elif value == '-Xclang' and arguments[index + 1].startswith('-W'):
            index += 1
        elif not value.startswith('-W'):
            compile_command.append(value)
        index += 1
    compile_command += ['-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-c99-designator',
                        '-Wno-reorder-init-list', '-Wno-deprecated-enum-enum-conversion',
                        '-Wno-unnecessary-virtual-specifier', '-mgeneral-regs-only',
                        '-I', str(BASE / '.cache/xnu-work/osfmk'),
                        '-I', str(BASE / 'build/storage-abi/include'),
                        '-I', str(BASE / 'kits/VerifiedRoot/include'),
                        '-I', str(BASE / 'drivers/VirtioMmioBlock'),
                        '-I', str(DEVICE / 'drivers/StoreProbe'),
                        '-DNATIVE_VERIFIED_BLOCK=1', '-DNATIVE_VERIFIED_BLOCK_MULTI_POLICY=1',
                        '-DNATIVE_VERIFIED_BLOCK_UFS_EXPORTS=1',
                        '-DXNU_FAIRLADY_STORE_PROBE=1']
    command('ufs-compile', compile_command, record['directory'])
    old_ufs = BASE / 'build/native-ufs/libNativeUfs.a'
    ufs = OUTPUT / 'native-ufs/libNativeUfs.a'
    shutil.copyfile(old_ufs, ufs)
    command('ufs-archive', ['xcrun', 'ar', 'rcs', str(ufs), str(OUTPUT / 'native-ufs/NativeUfs.o')])
    entry = DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o'
    console = OUTPUT / 'boot-progress/libBootProgress.a'
    compile_command = json.loads((DEVICE / 'out/run87-analysis/console-compile-command.json').read_text())
    compile_command[compile_command.index('-o') + 1] = str(OUTPUT / 'boot-progress/BootProgress.o')
    compile_command += ['-DXNU_FAIRLADY_STORE_PROBE=1', '-I', str(DEVICE / 'drivers/StoreProbe')]
    directory = BASE / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT'
    command('console-compile', compile_command, directory)
    command('console-archive', ['xcrun', 'ar', 'rcs', str(console), str(OUTPUT / 'boot-progress/BootProgress.o'), str(entry)])
    link = json.loads((DEVICE / 'out/run87-analysis/kernel-link-command.json').read_text())
    objects = Path(link[link.index('-filelist') + 1]).read_text().splitlines()
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_text('\n'.join(objects) + '\n')
    link[link.index('-filelist') + 1] = str(filelist)
    replacements = {str(old_ufs): str(ufs),
                    str(DEVICE / 'out/run87-build/fairlady/boot-progress/libBootProgress.a'): str(console)}
    reused = [Path(name) for name in objects] + [entry]
    for index, value in enumerate(link):
        if value.startswith('-Wl,-force_load,'):
            path = value.split('-Wl,-force_load,', 1)[1]
            if path in replacements:
                link[index] = '-Wl,-force_load,' + replacements[path]
            else:
                reused.append(Path(path))
    inputs = {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    kernel = OUTPUT / 'kernel/kernel.macho'
    link[link.index('-o') + 1] = str(kernel)
    command('kernel-link', link, directory.parent.parent)
    assert inputs == {str(path): digest(path) for path in reused}
    sources = list(source.glob('*.h')) + [source / 'NativeUfs.cpp']
    sources += list((DEVICE / 'drivers/StoreProbe').glob('*.h'))
    sources += [DEVICE / 'drivers/BootProgress/BootProgress.c', DEVICE / 'scripts/build-run40-source-prelink.py']
    report = dict(full_source_kernel_relink=True, binary_patching=False, readonly_store_probe=True,
                  physical_writes_disabled_in_source=True, store_mode=1, log_mode=0,
                  ram_seed_bytes=33554432, owned_memory_bytes=536870912, hud_rows=14,
                  display_archive_reused=True, userspace_services_unchanged=True,
                  source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources},
                  source_kernel_sha256=digest(kernel), reused_inputs_revalidated=True, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run88 source build passed: ' + digest(kernel), flush=True)


if __name__ == '__main__':
    main()
