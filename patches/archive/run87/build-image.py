import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run87-analysis'
for phase in ('prelink', 'pack'):
    command = json.loads((DEVICE / f'out/run86-analysis/{phase}-command.json').read_text())
    command = [value.replace('run86', 'run87').replace('lsd-diagnostic-boot', 'seeding-activity-boot') for value in command]
    (ANALYSIS / f'{phase}-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / f'{phase}.log').open('wb') as stream:
        subprocess.run(command, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(phase + ' passed', flush=True)
