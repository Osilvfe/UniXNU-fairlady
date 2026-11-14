import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run80-analysis'
PREVIOUS = DEVICE / 'out/run79-analysis'
OUTPUT = DEVICE / 'out/run80-build/fairlady'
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
    console = OUTPUT / 'boot-progress'
    console.mkdir(parents=True, exist_ok=True)
    kernel.parent.mkdir(parents=True, exist_ok=True)
    command = json.loads((PREVIOUS / 'kernel-link-command.json').read_text())
    original_list = Path(command[command.index('-filelist') + 1])
    objects = original_list.read_text().splitlines()
    old_mac, = [value for value in objects if value.endswith('/mac_base.o')]
    old_console = str(DEVICE / 'out/run79-build/fairlady/boot-progress/libBootProgress.a')
    entry = DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o'
    reused = [Path(value) for value in objects if value != old_mac]
    reused += [Path(value.split('-Wl,-force_load,', 1)[1]) for value in command
               if value.startswith('-Wl,-force_load,') and not value.endswith(old_console)]
    reused.append(entry)
    inputs = {str(path): digest(path) for path in reused}
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(inputs, indent=2) + '\n')
    recipe = json.JSONDecoder().raw_decode((BASE / 'security/DEVELOPMENT/mac_base.o.json').read_text())[0]
    compile_command = recipe['arguments'].copy()
    source_index, = [index for index, value in enumerate(compile_command) if value.endswith('/mac_base.c')]
    source = OUTPUT / 'xnu-source/security/mac_base.c'
    compile_command[source_index] = str(source)
    compile_command[compile_command.index('-o') + 1] = str(OUTPUT / 'kernel/mac_base.o')
    compile_command.append('-DXNU_FAIRLADY_REQUIRE_SANDBOX=1')
    run('mac-base-compile', compile_command, recipe['directory'])
    compile_command = json.loads((PREVIOUS / 'console-compile-command.json').read_text())
    compile_command[compile_command.index('-o') + 1] = str(console / 'BootProgress.o')
    run('console-compile', compile_command, BASE / 'osfmk/DEVELOPMENT')
    run('console-archive', ['xcrun', 'ar', 'rcs', str(console / 'libBootProgress.a'),
                          str(console / 'BootProgress.o'), str(entry)])
    dump = subprocess.check_output(['llvm-objdump', '-d', '--no-show-raw-insn', '--no-leading-addr',
                                    str(console / 'BootProgress.o')], text=True)
    assert not re.search(r'\b(?:[qds][0-9]+|v[0-9]+\.[0-9a-z]+)\b', dump)
    imports = subprocess.check_output(['xcrun', 'nm', '-u', str(console / 'BootProgress.o')], text=True)
    assert not any(name in imports for name in ('_memset', '_memcpy', '_bzero', 'stack_chk', 'chkstk'))
    (ANALYSIS / 'console-imports.txt').write_text(imports)
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_text('\n'.join(str(OUTPUT / 'kernel/mac_base.o') if value == old_mac else value for value in objects) + '\n')
    command[command.index('-filelist') + 1] = str(filelist)
    assert command.count('-Wl,-force_load,' + old_console) == 1
    command = [value.replace(old_console, str(console / 'libBootProgress.a')) for value in command]
    command[command.index('-o') + 1] = str(kernel)
    run('kernel-link', command, BASE)
    assert inputs == {str(path): digest(path) for path in reused}
    sources = [DEVICE / 'drivers/BootProgress' / name for name in
               ('BootProgress.c', 'ContainerCallTrace.h', 'ContainerXpcTrace.h')]
    sources.append(source)
    report = {
        'full_source_kernel_relink': True, 'binary_patching': False,
        'mac_base_recompiled': True, 'required_sandbox_guard_explicitly_enabled': True,
        'run78_initial_var_and_run74_svc_objects_reused': True,
        'link_inputs_revalidated_before_after': True,
        'source_sha256': {str(path.relative_to(DEVICE)): digest(path) for path in sources},
        'mac_base_object_sha256': digest(OUTPUT / 'kernel/mac_base.o'),
        'source_kernel_sha256': digest(kernel), 'hardware_tested': False,
    }
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run80 source MAC guard and console compiled; full kernel linked: ' + digest(kernel), flush=True)


if __name__ == '__main__':
    main()
