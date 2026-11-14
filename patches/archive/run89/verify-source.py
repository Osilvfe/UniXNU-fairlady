import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run88/verify-source.py'
source = previous.read_text().replace('out/run88', 'out/run89')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
for phase in ('ufs', 'console'):
    command = json.loads((DEVICE / f'out/run89-analysis/{phase}-compile-command.json').read_text())
    assert '-DXNU_FAIRLADY_STORE_PROBE=1' in command
    assert '-DXNU_FAIRLADY_STORE_SCAN=1' in command
assert '#define XNU_FAIRLADY_STORE_SCAN 0' in (DEVICE / 'drivers/StoreProbe/StoreProbeImpl.h').read_text()
report_path = DEVICE / 'out/run89-analysis/source-validation.json'
report = json.loads(report_path.read_text())
report.update(fullscan_default_off_and_explicitly_enabled=True)
report_path.write_text(json.dumps(report, indent=2) + '\n')
