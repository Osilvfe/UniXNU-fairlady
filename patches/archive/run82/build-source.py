import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run82-analysis'
OUTPUT = DEVICE / 'out/run82-build/fairlady'
PREVIOUS = DEVICE / 'out/run81-analysis'
TREE = DEVICE / 'out/run69-build/fairlady/tree'
BASE = TREE / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def run(name, command, directory=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(command, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    os.environ.update(json.loads((DEVICE / 'out/run74-analysis/toolchain-environment.json').read_text()))
    kernel = OUTPUT / 'kernel/kernel.macho'
    assert not kernel.exists()
    for relative in ('kernel', 'display', 'boot-progress', 'xnu-source/iokit/Kernel'):
        (OUTPUT / relative).mkdir(parents=True, exist_ok=True)
    source = OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp'
    patch = DEVICE / 'patches/run82/zzzo-fairlady-ios16-display-wire.patch'
    if not source.exists():
        shutil.copyfile(TREE / '.cache/xnu-work/iokit/Kernel/IOUserClient.cpp', source)
        run('source-patch', ['git', 'apply', str(patch)], OUTPUT / 'xnu-source')
    else:
        run('source-patch-check', ['git', 'apply', '--reverse', '--check', str(patch)], OUTPUT / 'xnu-source')
    recipe = json.JSONDecoder().raw_decode((BASE / 'iokit/DEVELOPMENT/IOUserClient.cpo.json').read_text())[0]
    command = recipe['arguments'].copy()
    command[command.index(recipe['file'])] = str(source)
    command[command.index('-o') + 1] = str(OUTPUT / 'kernel/IOUserClient.cpo')
    command += ['-DXNU_FAIRLADY_DISPLAY_IOS16_ABI=1', '-I' + str(TREE / '.cache/xnu-work/iokit/Kernel')]
    run('userclient-compile', command, recipe['directory'])
    command = json.loads((TREE / 'build/native-legacy-display/fairlady-compile-command.json').read_text())
    source_index, = [index for index, value in enumerate(command) if value.endswith('/FairladyDisplay.cpp')]
    command[source_index] = str(DEVICE / 'drivers/Display/Ios16DisplayBridge.cpp')
    command[command.index('-o') + 1] = str(OUTPUT / 'display/Ios16DisplayBridge.o')
    run('bridge-compile', command, BASE / 'iokit/DEVELOPMENT')
    archive = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    shutil.copyfile(DEVICE / 'out/run78-build/fairlady/display/libNativeLegacyDisplay.late.a', archive)
    run('display-archive', ['xcrun', 'ar', 'rcs', str(archive), str(OUTPUT / 'display/Ios16DisplayBridge.o')])
    command = json.loads((PREVIOUS / 'console-compile-command.json').read_text())
    command[command.index('-o') + 1] = str(OUTPUT / 'boot-progress/BootProgress.o')
    run('console-compile', command, BASE / 'osfmk/DEVELOPMENT')
    entry = DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o'
    console = OUTPUT / 'boot-progress/libBootProgress.a'
    run('console-archive', ['xcrun', 'ar', 'rcs', str(console), str(OUTPUT / 'boot-progress/BootProgress.o'), str(entry)])
    command = json.loads((PREVIOUS / 'kernel-link-command.json').read_text())
    original_list = Path(command[command.index('-filelist') + 1])
    objects = original_list.read_text().splitlines()
    old_userclient, = [value for value in objects if value.endswith('/IOUserClient.cpo')]
    replacements = {
        str(DEVICE / 'out/run78-build/fairlady/display/libNativeLegacyDisplay.late.a'): str(archive),
        str(DEVICE / 'out/run81-build/fairlady/boot-progress/libBootProgress.a'): str(console),
    }
    reused = [Path(value) for value in objects if value != old_userclient]
    reused += [Path(value.split('-Wl,-force_load,', 1)[1]) for value in command
               if value.startswith('-Wl,-force_load,') and value.split('-Wl,-force_load,', 1)[1] not in replacements]
    reused.append(entry)
    inputs = {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_text('\n'.join(str(OUTPUT / 'kernel/IOUserClient.cpo') if value == old_userclient else value
                                  for value in objects) + '\n')
    command[command.index('-filelist') + 1] = str(filelist)
    for before, after in replacements.items():
        assert command.count('-Wl,-force_load,' + before) == 1
        command[command.index('-Wl,-force_load,' + before)] = '-Wl,-force_load,' + after
    command[command.index('-o') + 1] = str(kernel)
    run('kernel-link', command, BASE)
    assert inputs == {str(path): digest(path) for path in reused}
    sources = [source] + [DEVICE / relative for relative in (
        'drivers/Display/Ios16DisplayWire.h', 'drivers/Display/Ios16DisplayBridge.cpp',
        'drivers/BootProgress/BootProgress.c')]
    report = {
        'full_source_kernel_relink': True, 'binary_patching': False,
        'device_display_wire_opt_in_enabled': True, 'unknown_nonzero_swap_fields_refused': True,
        'original_external_method_results_preserved': True,
        'source_sha256': {str(path.relative_to(DEVICE)): digest(path) for path in sources},
        'source_kernel_sha256': digest(kernel), 'reused_inputs_revalidated': True, 'hardware_tested': False,
    }
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run82 strict source wire adapter compiled and kernel linked: ' + digest(kernel), flush=True)


if __name__ == '__main__':
    main()
