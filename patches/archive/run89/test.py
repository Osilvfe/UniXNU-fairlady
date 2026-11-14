import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run88/test.py'
source = previous.read_text().replace('out/run88', 'out/run89').replace('run88-root', 'run89-root')
source = source.replace("('store', ['-DXNU_FAIRLADY_UI_ROLE_PROBE=1'", "('store', ['-DXNU_FAIRLADY_STORE_SCAN=1', '-DXNU_FAIRLADY_UI_ROLE_PROBE=1'")
runner = {'__file__': str(previous)}
exec(compile(source, str(previous), 'exec'), runner)
run = runner['run']
ANALYSIS = DEVICE / 'out/run89-analysis'
run('fullscan-compile', ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
    '-fsanitize=address,undefined', '-I', str(DEVICE / 'drivers/StoreProbe'),
    '-I', str(DEVICE / 'out/linux-controller/drivers/RamBlock'),
    str(DEVICE / 'drivers/StoreProbe/ScanTest.cpp'), '-o', str(ANALYSIS / 'test-fullscan')])
run('fullscan-test', [str(ANALYSIS / 'test-fullscan')])
report = json.loads((ANALYSIS / 'tests-passed.json').read_text())
report.update(full_window_scan=True, actual_worker_entry=True)
(ANALYSIS / 'tests-passed.json').write_text(json.dumps(report, indent=2) + '\n')
