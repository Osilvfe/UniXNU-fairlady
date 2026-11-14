import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run89-analysis'
for phase in ('prelink', 'pack'):
    command = json.loads((DEVICE / f'out/run88-analysis/{phase}-command.json').read_text())
    command = [value.replace('run88', 'run89').replace('store-readonly-boot', 'store-fullscan-boot')
               for value in command]
    (ANALYSIS / f'{phase}-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / f'{phase}.log').open('wb') as stream:
        subprocess.run(command, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(phase + ' passed', flush=True)
