import hashlib
import json
from pathlib import Path
import plistlib
import re
import runpy


DEVICE = Path(__file__).resolve().parents[2]
BASE = runpy.run_path(str(DEVICE / 'patches/run104/policy.py'))
JOBS = BASE['JOBS']
qualify_jobs = BASE['qualify_jobs']
PREFERENCES_PATH = '/private/var/mobile/Library/Preferences/com.apple.springboard.plist'
PREFERENCES = dict(SBDisableAutoDim=True, SBDontDimOrLockOnAC=True, SBDisableIdleSleep=True)


def generate(original):
    previous, disabled, report = BASE['generate'](original)
    separator = '\n};\nstatic const uint8_t fairlady_initial_var_bytes[] = {\n'
    entries, encoded = previous.split(separator)
    parent = '"/private/var/mobile/Library/Preferences", 0, 0755, 501, 501,'
    if parent not in entries or PREFERENCES_PATH in entries:
        raise ValueError('Require original mobile preferences directory and no existing SpringBoard preference file')
    content = plistlib.dumps(PREFERENCES, fmt=plistlib.FMT_XML, sort_keys=True)
    offset = report['original_content_bytes'] + len(disabled)
    entries = entries.replace('FAIRLADY_INITIAL_VAR_COUNT = 207', 'FAIRLADY_INITIAL_VAR_COUNT = 208')
    entries += '\n    {%s, 0, 0600, 501, 501, %u, %u, 2},' % (json.dumps(PREFERENCES_PATH), offset, len(content))
    extra = ''.join('    ' + ','.join(f'0x{value:02x}' for value in content[start:start + 32]) + ',\n'
                    for start in range(0, len(content), 32))
    generated = entries + separator + encoded[:-3] + extra + '};\n'
    before = bytes(int(value, 16) for value in re.findall(r'0x([0-9a-f]{2})', encoded))
    after = bytes(int(value, 16) for value in re.findall(r'0x([0-9a-f]{2})', generated.split(separator)[1]))
    if after != before + content or len(before) != offset:
        raise ValueError('Previous initial-var content changed')
    report.update(entries=208, previous_entries=207, generated_header_sha256=hashlib.sha256(generated.encode()).hexdigest(),
                  preferences_path=PREFERENCES_PATH, preferences=PREFERENCES, preferences_offset=offset,
                  preferences_bytes=len(content), preferences_sha256=hashlib.sha256(content).hexdigest(),
                  preferences_mode='0600', preferences_owner=501, preferences_group=501,
                  lock_state_or_blank_handling_changed=False, idle_sleep_preference_experiment=True)
    return generated, disabled, report
