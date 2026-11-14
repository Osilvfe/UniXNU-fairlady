import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run95'


def main():
    previous = DEVICE / 'patches/run94/test.py'
    source = previous.read_text().replace('out/current/run94', 'out/current/run95').replace('RUN94', 'RUN95')
    source = source.replace("str(OUTPUT / 'display')", "str(DEVICE / 'out/current/run94/build/fairlady/display')")
    namespace = {'__file__': str(previous), '__name__': 'run94_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    subprocess.run(['python', str(Path(__file__).with_name('memory-test.py'))], check=True)
    sdk = DEVICE / 'out/build-support/xnu-sdk'
    with tempfile.TemporaryDirectory(prefix='run95-sparse-') as temporary:
        directory = Path(temporary)
        binary = directory / 'sparse-test'
        flags = ['clang++', '-std=c++17', '-g', '-fsanitize=address,undefined',
                 '-I' + str(sdk / 'drivers/RamBlock')]
        subprocess.run([*flags, str(Path(__file__).with_name('sparse-test.cpp')), '-o', str(binary)], check=True)
        subprocess.run([str(binary), str(CURRENT / 'build/fairlady/data/ram-data.img')], check=True)
        upstream = (sdk / 'drivers/RamBlock/Test/sparse.cpp').read_text().replace(
            '#include "../SparseDisk.h"', '#include "SparseDisk.h"').replace('0x80001000', '0x10000001000')
        test = directory / 'upstream.cpp'
        test.write_text(upstream)
        subprocess.run([*flags, str(test), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
        console = (DEVICE / 'drivers/BootProgress/Test/console.c').read_text().replace(
            '#include "../BootProgress.c"', '#include "' + str(CURRENT / 'build/fairlady/boot-progress/BootProgress.c') + '"')
        (directory / 'console.c').write_text(console + '\nunsigned native_owner_initial_var_entries = 205;\n')
        execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
        execute(directory, 'memory-hud', Path(__file__).with_name('memory-hud-test.c').read_text(),
                         ['-std=gnu17', '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
                          '-I' + str(sdk / 'drivers/DarwinBoot/DarwinBootPkg/Driver'),
                          '-I' + str(CURRENT / 'build/fairlady/boot-progress')])
    report = json.loads((CURRENT / 'analysis/host-tests.json').read_text())
    report.update(real_1gib_seed_sparse_import_and_io=True, old_32mib_boundary_crossed=True,
                  sparse_allocation_failure_and_bounds_checked=True)
    (CURRENT / 'analysis/host-tests.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
