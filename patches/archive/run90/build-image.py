import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
for phase in ('prelink', 'pack'):
    command = json.loads((DEVICE / f'out/run89-analysis/{phase}-command.json').read_text())
    command = [value.replace('run89', 'run90').replace('store-fullscan-boot', 'persistent-data-boot')
               .replace('--allow-readonly-store-probe', '--allow-persistent-data')
               .replace('sheng-data-persist=1', 'sheng-data-persist=2') for value in command]
    (ANALYSIS / f'{phase}-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / f'{phase}.log').open('wb') as stream:
        subprocess.run(command, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(phase + ' passed', flush=True)
