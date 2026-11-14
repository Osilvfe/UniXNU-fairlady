from pathlib import Path
import textwrap
from types import SimpleNamespace


DEVICE = Path(__file__).resolve().parents[2]
source = (DEVICE / 'scripts/build-run40-source-prelink.py').read_text()
start = source.index("        store_probe = getattr(arguments, 'allow_readonly_store_probe', False)")
end = source.index('    config_changed =', start)
code = compile(textwrap.dedent(source[start:end]), 'actual-package-profile-guard', 'exec')
seed_digest = 'f88c589516222aa19e44d6a7fae3b3b761d5640fd1b405886b721a68dd82842f'


def check(probe, persistent, arguments, accepted, digest=seed_digest):
    context = {'arguments': SimpleNamespace(allow_readonly_store_probe=probe, allow_persistent_data=persistent),
               'append_arguments': arguments, 'data_report': {'sha256': digest}}
    try:
        exec(code, context)
    except ValueError:
        assert not accepted, arguments
    else:
        assert accepted, arguments


check(False, False, ['sheng-data-persist=0'], True)
check(True, False, ['sheng-data-persist=1'], True)
base = ['sheng-data-persist=2', 'sheng-log-reserve=1024']
check(False, True, base, True)
check(True, True, base, False)
for mode in ('0', '1', '3', '99'):
    check(False, True, ['sheng-data-persist=' + mode, 'sheng-log-reserve=1024'], False)
for extra in ('sheng-log=0', 'sheng-log=1', 'sheng-data-reset=0', 'sheng-data-reset=1',
              'sheng-aks=0', 'sheng-log-reserve=0', 'sheng-data-persist=0'):
    check(False, True, base + [extra], False)
check(False, True, base[:1], False)
check(False, True, base, False, '0' * 64)
print('PASS actual package guard: legacy0, readonly1, explicit persistent2, incompatible flags/modes/reset/log/aks/reserve/seed refusal')
