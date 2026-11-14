import json
from pathlib import Path
import plistlib
import re
import runpy


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run105'


def main():
    previous = DEVICE / 'patches/run104/test.py'
    source = previous.read_text().replace('out/current/run104', 'out/current/run105').replace('RUN104', 'RUN105')
    source = source.replace('patches/run104/native-dispatch-test.py', 'patches/run105/native-dispatch-test.py')
    source = source.replace('207', '208')
    source = source.replace("harness.replace('197', '208').replace('198', '208')",
                            "harness.replace('197', '208').replace('198', '209')")
    namespace = {'__file__': str(Path(__file__).resolve()), '__name__': 'run104_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    policy = runpy.run_path(str(Path(__file__).with_name('policy.py')))
    report = json.loads((CURRENT / 'analysis/policy-input.json').read_text())
    generated = (CURRENT / 'build/fairlady/initial-var/FairladyInitialVarInput.h').read_text()
    encoded = generated.split('static const uint8_t fairlady_initial_var_bytes[] = {\n')[1]
    data = bytes(int(value, 16) for value in re.findall(r'0x([0-9a-f]{2})', encoded))
    preferences = data[report['preferences_offset']:report['preferences_offset'] + report['preferences_bytes']]
    assert plistlib.loads(preferences) == policy['PREFERENCES']
    assert set(policy['PREFERENCES']) == {'SBDisableAutoDim', 'SBDontDimOrLockOnAC', 'SBDisableIdleSleep'}
    assert report['preferences_mode'] == '0600' and report['preferences_owner'] == report['preferences_group'] == 501
    assert not report['setup_completion_flags_added'] and not report['lock_state_or_blank_handling_changed']
    path = CURRENT / 'analysis/host-tests.json'
    host = json.loads(path.read_text())
    host.update(three_only_idle_preferences_verified=True, original_207_entries_preserved=True,
                mobile_preferences_ownership_verified=True, no_setup_or_unlock_flags_added=True)
    path.write_text(json.dumps(host, indent=2) + '\n')


if __name__ == '__main__':
    main()
