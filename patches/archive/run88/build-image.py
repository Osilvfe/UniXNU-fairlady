import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run88-analysis'
for phase in ('prelink', 'pack'):
    command = json.loads((DEVICE / f'out/run87-analysis/{phase}-command.json').read_text())
    command = [value.replace('run87', 'run88').replace('seeding-activity-boot', 'store-readonly-boot')
               for value in command]
    if phase == 'pack':
        command = [value.replace('sheng-data-persist=0', 'sheng-data-persist=1') for value in command]
        command += ['--allow-readonly-store-probe', '--append-kernel-arg', 'sheng-log-reserve=1024']
    (ANALYSIS / f'{phase}-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / f'{phase}.log').open('wb') as stream:
        subprocess.run(command, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(phase + ' passed', flush=True)
