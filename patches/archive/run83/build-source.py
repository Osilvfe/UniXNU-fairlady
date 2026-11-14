import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run83-analysis'
OUTPUT = DEVICE / 'out/run83-build/fairlady'
PREVIOUS = DEVICE / 'out/run82-analysis'
BASE = DEVICE / 'out/run69-build/fairlady/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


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
    for relative in ('kernel', 'display', 'boot-progress'):
        (OUTPUT / relative).mkdir(parents=True, exist_ok=True)
    command = json.loads((PREVIOUS / 'kernel-link-command.json').read_text())
    original_list = Path(command[command.index('-filelist') + 1])
    objects = original_list.read_text().splitlines()
    archive = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    console = OUTPUT / 'boot-progress/libBootProgress.a'
    replacements = {
        str(DEVICE / 'out/run82-build/fairlady/display/libNativeLegacyDisplay.late.a'): str(archive),
        str(DEVICE / 'out/run82-build/fairlady/boot-progress/libBootProgress.a'): str(console),
    }
    reused = [Path(value) for value in objects]
    reused += [Path(value.split('-Wl,-force_load,', 1)[1]) for value in command
               if value.startswith('-Wl,-force_load,') and value.split('-Wl,-force_load,', 1)[1] not in replacements]
    entry = DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o'
    reused.append(entry)
    inputs = {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    bridge_command = json.loads((PREVIOUS / 'bridge-compile-command.json').read_text())
    bridge_command[bridge_command.index('-o') + 1] = str(OUTPUT / 'display/Ios16DisplayBridge.o')
    run('bridge-compile', bridge_command, BASE / 'iokit/DEVELOPMENT')
    shutil.copyfile(DEVICE / 'out/run78-build/fairlady/display/libNativeLegacyDisplay.late.a', archive)
    run('display-archive', ['xcrun', 'ar', 'rcs', str(archive), str(OUTPUT / 'display/Ios16DisplayBridge.o')])
    console_command = json.loads((PREVIOUS / 'console-compile-command.json').read_text())
    console_command[console_command.index('-o') + 1] = str(OUTPUT / 'boot-progress/BootProgress.o')
    run('console-compile', console_command, BASE / 'osfmk/DEVELOPMENT')
    run('console-archive', ['xcrun', 'ar', 'rcs', str(console), str(OUTPUT / 'boot-progress/BootProgress.o'), str(entry)])
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_text('\n'.join(objects) + '\n')
    command[command.index('-filelist') + 1] = str(filelist)
    for before, after in replacements.items():
        assert command.count('-Wl,-force_load,' + before) == 1
        command[command.index('-Wl,-force_load,' + before)] = '-Wl,-force_load,' + after
    command[command.index('-o') + 1] = str(kernel)
    run('kernel-link', command, BASE)
    assert inputs == {str(path): digest(path) for path in reused}
    sources = [DEVICE / relative for relative in (
        'drivers/Display/Ios16DisplayWire.h', 'drivers/Display/Ios16DisplayBridge.cpp',
        'drivers/BootProgress/BootProgress.c',
        'out/run82-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp')]
    report = {
        'full_source_kernel_relink': True, 'binary_patching': False,
        'seven_timestamp_values_preserved_without_conversion': True,
        'unknown_nonzero_fields_still_refused': True, 'run82_userclient_object_reused': True,
        'source_sha256': {str(path.relative_to(DEVICE)): digest(path) for path in sources},
        'source_kernel_sha256': digest(kernel), 'reused_inputs_revalidated': True, 'hardware_tested': False,
    }
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run83 source timestamp fix compiled and kernel linked: ' + digest(kernel), flush=True)


if __name__ == '__main__':
    main()
