import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[2]
PREVIOUS = ROOT / 'out/current/run205'
CURRENT = ROOT / 'out/current/run206'


def main(command):
    reused = {}
    for name in ('native-ufs/libNativeUfs.a', 'native-ufs/NativeUfs.o', 'owner-policy/libVerifiedRootProbe.a'):
        source = PREVIOUS / 'build/fairlady' / name
        target = CURRENT / 'build/fairlady' / name
        shutil.copyfile(source, target)
        expected = hashlib.sha256(source.read_bytes()).hexdigest()
        assert hashlib.sha256(target.read_bytes()).hexdigest() == expected
        reused[str(source.relative_to(ROOT))] = expected
        reused[str(target.relative_to(ROOT))] = expected
    original = json.loads((PREVIOUS / 'analysis/packed-policy.json').read_text())
    original['unchanged_run200_archives_reused'] = reused
    (CURRENT / 'analysis/packed-policy.json').write_text(json.dumps(original, indent=2) + '\n')
    return original

