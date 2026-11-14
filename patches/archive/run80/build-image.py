import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run80-analysis'
for phase in ('prelink', 'pack'):
    command = json.loads((DEVICE / f'out/run79-analysis/{phase}-command.json').read_text())
    command = [value.replace('run79', 'run80').replace('xpc-reason-boot', 'sandbox-policy-boot') for value in command]
    if phase == 'prelink':
        assert 'com.apple.security.sandbox' not in command
        command += ['--root', 'com.apple.security.sandbox']
    (ANALYSIS / f'{phase}-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / f'{phase}.log').open('wb') as stream:
        subprocess.run(command, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(phase + ' passed', flush=True)
