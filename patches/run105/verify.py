from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
template = DEVICE / 'patches/run104/verify.py'
source = template.read_text()
changes = {
    "CURRENT = DEVICE / 'out/current/run104'": "CURRENT = DEVICE / 'out/current/run105'",
    "PREVIOUS = DEVICE / 'out/current/run103'": "PREVIOUS = DEVICE / 'out/current/run104'",
    'artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img': 'artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img',
    'artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img': 'artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img',
    '095f99034b432d688b91e06ce28ae6871ce6ad8963fdf5a85301ae992ff34d7b': '28e79243ac914a7dba5ea7a98c6b32d9713c8810fff2565c317199f70606c39f',
    "assert b'RUN104 / 21H461' in kernel and b'RUN103 / 21H461' not in kernel": "assert b'RUN105 / 21H461' in kernel and b'RUN104 / 21H461' not in kernel",
    'out/current/run92/build/fairlady/kernel/kern_exec.o': 'out/current/run104/build/fairlady/kernel/kern_exec.o',
    'entries=207': 'entries=208',
    "expected_policy['entries'] == 207": "expected_policy['entries'] == 208",
    'len(rows) == 207': 'len(rows) == 208',
    'appended_entries=2': 'appended_entries=3',
    'patches/run104/initial-var-policy.patch': 'patches/run105/initial-var-policy.patch',
    'patches/run104/console.patch': 'patches/run105/console.patch',
    'actual_207_entry_policy_bootstrap_exercised': 'actual_208_entry_policy_bootstrap_exercised',
    'display_archive_identical_to_run103': 'display_archive_identical_to_run104',
    'trust_seed_adt_config_identical_to_run103': 'trust_seed_adt_config_identical_to_run104',
}
for before, after in changes.items():
    assert source.count(before) >= 1, before
    source = source.replace(before, after)
before = "    assert expected_policy['entries'] == 208\n"
after = before + "    assert expected_policy['preferences'] == dict(SBDisableAutoDim=True, SBDontDimOrLockOnAC=True, SBDisableIdleSleep=True)\n"
source = source.replace(before, after)
before = "    compiled_policy = dict(entries=208,"
after = "    import plistlib\n    preferences = read(symbols['_fairlady_initial_var_bytes'] + expected_policy['preferences_offset'], expected_policy['preferences_bytes'])\n    assert plistlib.loads(preferences) == expected_policy['preferences']\n" + before
source = source.replace(before, after)
source = source.replace("'migrated_marker_included', 'policy_and_vfs_failure_controls_exercised'",
                        "'migrated_marker_included', 'policy_and_vfs_failure_controls_exercised', 'three_only_idle_preferences_verified'")
namespace = {'__file__': str(Path(__file__).resolve()), '__name__': 'run105_verify'}
exec(compile(source, str(template), 'exec'), namespace)


if __name__ == '__main__':
    namespace['main']()
