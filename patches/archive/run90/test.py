import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'


def run(name, arguments):
    with (ANALYSIS / f'{name}.log').open('wb') as stream:
        subprocess.run(arguments, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


run('persistent-compile', ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-g',
    '-fsanitize=address,undefined', '-I', str(DEVICE / 'drivers/PersistentData'),
    '-I', str(DEVICE / 'out/run90-build/fairlady/ram-source'),
    str(DEVICE / 'drivers/PersistentData/Test.cpp'), '-o', str(ANALYSIS / 'test-persistent')])
run('persistent', [str(ANALYSIS / 'test-persistent')])
run('package-profile', ['python', 'patches/run90/test-package.py'])
run('ram-lifecycle-runner', ['python', 'patches/run90/test-ram-lifecycle.py'])
run('persistent-var-runner', ['python', 'patches/run90/test-persistent-var.py'])
run('initial-var-original', ['python', 'scripts/test-fairlady-initial-var.py',
                           '--input', 'out/run78-build/fairlady/initial-var/FairladyInitialVarInput.h'])
run('ufs-runner', ['python', 'patches/run90/test-ufs.py'])

previous = DEVICE / 'patches/run88/test.py'
source = previous.read_text().replace('out/run88', 'out/run90').replace('run88-root', 'run90-root')
source = source.replace("('store', ['-DXNU_FAIRLADY_UI_ROLE_PROBE=1'",
                        "('store', ['-DXNU_FAIRLADY_PERSIST_DATA=1', '-DXNU_FAIRLADY_UI_ROLE_PROBE=1'")
source = source.replace(", '-DXNU_FAIRLADY_STORE_PROBE=1'", '')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
report_path = ANALYSIS / 'tests-passed.json'
report = json.loads(report_path.read_text())
report.pop('physical_entry', None)
report.update(persistent_dense_overlay=True, strict_no_overwrite=True, initial_var_marker=True,
              actual_ram_discovery_and_failure_gates=True,
              actual_ufs_two_phase=True, actual_fua_commands=True, mmu_off_alignment=True,
              hardware_durability_tested=False)
report_path.write_text(json.dumps(report, indent=2) + '\n')
