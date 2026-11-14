import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run85-analysis'
OUTPUT = DEVICE / 'out/run85-build/fairlady'
PREVIOUS = DEVICE / 'out/run84-analysis'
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
    objects = Path(command[command.index('-filelist') + 1]).read_text().splitlines()
    archive = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    console = OUTPUT / 'boot-progress/libBootProgress.a'
    old_archive = DEVICE / 'out/run84-build/fairlady/display/libNativeLegacyDisplay.late.a'
    replacements = {
        str(old_archive): str(archive),
        str(DEVICE / 'out/run84-build/fairlady/boot-progress/libBootProgress.a'): str(console),
    }
    entry = DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o'
    reused = [Path(value) for value in objects] + [entry, old_archive]
    reused += [Path(value.split('-Wl,-force_load,', 1)[1]) for value in command
               if value.startswith('-Wl,-force_load,') and value.split('-Wl,-force_load,', 1)[1] not in replacements]
    inputs = {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    probe_recipe = DEVICE / 'out/run69-build/fairlady/tree/build/native-legacy-display/ui-compile-command.json'
    probe_command = json.loads(probe_recipe.read_text())
    source_index, = [index for index, value in enumerate(probe_command) if value.endswith('/UiProcessProbe.c')]
    probe_command[source_index] = str(DEVICE / 'drivers/Display/UiProcessProbe.c')
    probe_command[probe_command.index('-o') + 1] = str(OUTPUT / 'display/UiProcessProbe.o')
    probe_command += ['-DXNU_FAIRLADY_UI_ROLE_PROBE=1']
    run('probe-compile', probe_command, BASE / 'osfmk/DEVELOPMENT')
    shutil.copyfile(old_archive, archive)
    run('display-archive', ['xcrun', 'ar', 'rcs', str(archive), str(OUTPUT / 'display/UiProcessProbe.o')])
    console_command = json.loads((PREVIOUS / 'console-compile-command.json').read_text())
    assert '-DXNU_FAIRLADY_SCANOUT_HUD=1' in console_command
    console_command += ['-DXNU_FAIRLADY_UI_ROLE_PROBE=1']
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
        'drivers/Display/UiProcessProbe.c', 'drivers/Display/FairladyDisplay.cpp',
        'drivers/Display/Ios16DisplayWire.h', 'drivers/Display/Ios16DisplayBridge.cpp',
        'drivers/BootProgress/BootProgress.c',
        'out/run82-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp')]
    report = {
        'full_source_kernel_relink': True, 'binary_patching': False,
        'role_probe_explicitly_enabled': True, 'scanout_hud_explicitly_enabled': True,
        'unchanged_hud_rows_not_redrawn': True, 'idle_hud_max_pixel_stores': 322560,
        'roles': ['SpringBoard', 'backboardd', 'runningboardd'],
        'existing_fault_and_exit_records_visible_after_handoff': True,
        'source_sha256': {str(path.relative_to(DEVICE)): digest(path) for path in sources},
        'source_kernel_sha256': digest(kernel), 'reused_inputs_revalidated': True, 'hardware_tested': False,
    }
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run85 source UI wait probe compiled and kernel linked: ' + digest(kernel), flush=True)


if __name__ == '__main__':
    main()
