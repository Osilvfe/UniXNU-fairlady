import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run79-analysis'
PREVIOUS = DEVICE / 'out/run78-analysis'
OUTPUT = DEVICE / 'out/run79-build/fairlady'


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
    console = OUTPUT / 'boot-progress'
    console.mkdir(parents=True, exist_ok=True)
    kernel.parent.mkdir(parents=True, exist_ok=True)
    command = json.loads((PREVIOUS / 'kernel-link-command.json').read_text())
    filelist = Path(command[command.index('-filelist') + 1])
    reused = [Path(value) for value in filelist.read_text().splitlines()]
    old_console = str(DEVICE / 'out/run78-build/fairlady/boot-progress/libBootProgress.a')
    reused += [Path(value.split('-Wl,-force_load,', 1)[1]) for value in command
               if value.startswith('-Wl,-force_load,') and not value.endswith(old_console)]
    reused.append(DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o')
    inputs = {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    compile_command = json.loads((PREVIOUS / 'console-compile-command.json').read_text())
    compile_command[compile_command.index('-o') + 1] = str(console / 'BootProgress.o')
    compile_directory = DEVICE / 'out/run69-build/fairlady/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    run('console-compile', compile_command, compile_directory / 'osfmk/DEVELOPMENT')
    run('console-archive', ['xcrun', 'ar', 'rcs', str(console / 'libBootProgress.a'),
                          str(console / 'BootProgress.o'), str(reused[-1])])
    dump = subprocess.check_output(['llvm-objdump', '-d', '--no-show-raw-insn', '--no-leading-addr',
                                    str(console / 'BootProgress.o')], text=True)
    assert not re.search(r'\b(?:[qds][0-9]+|v[0-9]+\.[0-9a-z]+)\b', dump)
    imports = subprocess.check_output(['xcrun', 'nm', '-u', str(console / 'BootProgress.o')], text=True)
    assert not any(name in imports for name in ('_memset', '_memcpy', '_bzero', 'stack_chk', 'chkstk'))
    (ANALYSIS / 'console-imports.txt').write_text(imports)
    assert command.count('-Wl,-force_load,' + old_console) == 1
    command = [value.replace(old_console, str(console / 'libBootProgress.a')) for value in command]
    command[command.index('-o') + 1] = str(kernel)
    run('kernel-link', command, compile_directory)
    assert inputs == {str(path): digest(path) for path in reused}
    sources = [DEVICE / 'drivers/BootProgress' / name for name in
               ('BootProgress.c', 'ContainerCallTrace.h', 'ContainerXpcTrace.h')]
    report = {
        'full_source_kernel_relink': True, 'binary_patching': False,
        'only_console_recompiled': True, 'run78_initial_var_and_run74_svc_objects_reused': True,
        'run78_link_inputs_revalidated_before_after': True,
        'source_sha256': {str(path.relative_to(DEVICE)): digest(path) for path in sources},
        'console_object_sha256': digest(console / 'BootProgress.o'),
        'source_kernel_sha256': digest(kernel), 'hardware_tested': False,
    }
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run79 source console compiled; full kernel linked: ' + digest(kernel), flush=True)


if __name__ == '__main__':
    main()
