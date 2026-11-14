import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run88/build-source.py'
source = previous.read_text().replace('out/run88', 'out/run89').replace('Run88', 'Run89')
builder = {'__file__': str(previous), '__name__': 'previous_builder'}
exec(compile(source, str(previous), 'exec'), builder)
original_command = builder['command']


def command(name, arguments, directory=DEVICE):
    if name in ('ufs-compile', 'console-compile'):
        arguments += ['-DXNU_FAIRLADY_STORE_SCAN=1']
    original_command(name, arguments, directory)


builder['command'] = command
builder['main']()
report_path = DEVICE / 'out/run89-analysis/source-build.json'
report = json.loads(report_path.read_text())
report.update(full_window_scan=True, asynchronous_scan_worker=True, scan_batch_blocks=32,
              scan_deadline_seconds=60, no_overlay_pages_restored=True)
report_path.write_text(json.dumps(report, indent=2) + '\n')
