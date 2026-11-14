import hashlib
import json
import plistlib
import re
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
ORIGINAL_HEADER_SHA256 = '679aa64755ac0f0a36580d6f6aadb3b651813cb783a62a2b323a184b6d5ca0e7'
ORIGINAL_BYTES = 611715
JOBS = {
    'com.apple.identityservicesd': {
        'sha256': '4b8e0cc764f49d92968883b0debafb7c915254c5f2c0f1dd76adb2cffb52e6fb',
        'arguments': ['/System/Library/PrivateFrameworks/IDS.framework/identityservicesd.app/identityservicesd'],
    },
    'com.apple.locationd': {
        'sha256': '61b778ecb5219048963d913867ade61226baf1f82a0439fd337eba9036573bc2',
        'arguments': ['/usr/libexec/locationd'],
    },
}
DIRECTORY = '/private/var/db/com.apple.xpc.launchd'


def qualify_jobs(directory):
    records = {}
    for label, expected in JOBS.items():
        raw = (directory / 'System/Library/LaunchDaemons' / (label + '.plist')).read_bytes()
        task = plistlib.loads(raw)
        digest = hashlib.sha256(raw).hexdigest()
        if (digest != expected['sha256'] or task.get('Label') != label or
                task.get('ProgramArguments') != expected['arguments'] or task.get('Program') is not None):
            raise ValueError('Require original 21H461 task identity: ' + label)
        records[label] = dict(sha256=digest, program_arguments=task['ProgramArguments'])
    return records


def generate(original):
    if hashlib.sha256(original.encode()).hexdigest() != ORIGINAL_HEADER_SHA256:
        raise ValueError('Require original matched 205-entry initial-var source')
    payload = plistlib.dumps({label: True for label in JOBS}, fmt=plistlib.FMT_XML, sort_keys=True)
    policy_path = DIRECTORY + '/disabled.plist'
    marker_path = DIRECTORY + '/disabled.migrated'
    separator = '\n};\nstatic const uint8_t fairlady_initial_var_bytes[] = {\n'
    if original.count(separator) != 1 or not original.endswith('\n};\n'):
        raise ValueError('Unexpected original input layout')
    entries, encoded = original.split(separator)
    if re.search(r'"' + re.escape(DIRECTORY) + r'", 0, 0755, 0, 0,', entries) is None:
        raise ValueError('Require original root-owned launchd policy directory')
    if policy_path in entries or marker_path in entries:
        raise ValueError('Original input already contains an override policy')
    original_bytes = bytes(int(value, 16) for value in re.findall(r'0x([0-9a-f]{2})', encoded))
    if len(original_bytes) != ORIGINAL_BYTES:
        raise ValueError('Unexpected original initial-var content length')
    entries = entries.replace('FAIRLADY_INITIAL_VAR_COUNT = 205', 'FAIRLADY_INITIAL_VAR_COUNT = 207')
    entries += '\n    {%s, 0, 0644, 0, 0, %u, %u, 2},' % (json.dumps(policy_path), ORIGINAL_BYTES, len(payload))
    entries += '\n    {%s, 0, 0644, 0, 0, %u, 0, 2},' % (json.dumps(marker_path), ORIGINAL_BYTES + len(payload))
    extra = ''.join('    ' + ','.join(f'0x{value:02x}' for value in payload[offset:offset + 32]) + ',\n'
                    for offset in range(0, len(payload), 32))
    header = entries + separator + encoded[:-3] + extra + '};\n'
    actual = bytes(int(value, 16) for value in re.findall(r'0x([0-9a-f]{2})', header.split(separator)[1]))
    if actual != original_bytes + payload:
        raise ValueError('Generated source does not preserve original bytes')
    report = dict(build='21H461', original_entries=205, entries=207, original_content_bytes=ORIGINAL_BYTES,
                  original_header_sha256=ORIGINAL_HEADER_SHA256, generated_header_sha256=hashlib.sha256(header.encode()).hexdigest(),
                  disabled_jobs=list(JOBS), policy_path=policy_path, policy_bytes=len(payload),
                  policy_sha256=hashlib.sha256(payload).hexdigest(), marker_path=marker_path, marker_bytes=0,
                  mode='0644', owner=0, group=0, original_entries_and_content_preserved=True,
                  ram_only=True, setup_completion_flags_added=False, kernel_or_user_code_fixups_added=False,
                  hardware_tested=False)
    return header, payload, report
