import json
from pathlib import Path
import plistlib
import runpy
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run104'


def main():
    previous = DEVICE / 'patches/run103/test.py'
    source = previous.read_text().replace('out/current/run103', 'out/current/run104').replace('RUN103', 'RUN104')
    source = source.replace("str(Path(__file__).with_name('native-dispatch-test.py'))",
                            "str(DEVICE / 'patches/run104/native-dispatch-test.py')")
    namespace = {'__file__': str(previous), '__name__': 'run103_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    policy = runpy.run_path(str(Path(__file__).with_name('policy.py')))
    header = DEVICE / 'out/build-support/run92/sources/initial-var/FairladyInitialVarInput.h'
    generated, payload, report = policy['generate'](header.read_text())
    assert generated == (CURRENT / 'build/fairlady/initial-var/FairladyInitialVarInput.h').read_text()
    assert plistlib.loads(payload) == {'com.apple.identityservicesd': True, 'com.apple.locationd': True}
    assert report['entries'] == 207 and report['marker_bytes'] == 0 and report['mode'] == '0644'
    for invalid in (header.read_text().replace('205', '204', 1), header.read_text() + '\n'):
        try:
            policy['generate'](invalid)
        except ValueError:
            continue
        raise AssertionError('Changed original initial-var source accepted')
    jobs = CURRENT / 'analysis/original-jobs'
    policy['qualify_jobs'](jobs)
    with tempfile.TemporaryDirectory(prefix='fairlady-run104-') as temporary:
        directory = Path(temporary)
        job_directory = directory / 'System/Library/LaunchDaemons'
        job_directory.mkdir(parents=True)
        for label in policy['JOBS']:
            original = (jobs / 'System/Library/LaunchDaemons' / (label + '.plist')).read_bytes()
            (job_directory / (label + '.plist')).write_bytes(original)
        for mutation in ('Label', 'ProgramArguments'):
            label = next(iter(policy['JOBS']))
            path = job_directory / (label + '.plist')
            original = path.read_bytes()
            task = plistlib.loads(original)
            task[mutation] = 'other' if mutation == 'Label' else ['/usr/libexec/other']
            path.write_bytes(plistlib.dumps(task))
            try:
                policy['qualify_jobs'](directory)
            except ValueError:
                pass
            else:
                raise AssertionError('Changed original task accepted')
            path.write_bytes(original)
        execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
        harness = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-initial-var.py'))['HARNESS']
        harness = harness.replace('197', '207').replace('198', '208')
        execute(directory, 'policy-bootstrap', harness,
                ['-std=gnu17', '-D_DEFAULT_SOURCE', '-Wall', '-Wextra', '-Werror',
                 '-I' + str(CURRENT / 'build/fairlady/boot-progress'),
                 '-I' + str(CURRENT / 'build/fairlady/initial-var')])
    execution = (CURRENT / 'build/fairlady/xnu-source/bsd/kern/kern_exec.c').read_text()
    prepare = execution.index('if (!error) error = native_owner_initial_var_prepare(p, scratch, data_mount);')
    mount_guard = execution.rindex('if (actual != device || (vfs_flags(data_mount) & MNT_RDONLY)', 0, prepare)
    ready = execution.index('if (!error) native_owner_data_stage = 4;', prepare)
    assert mount_guard < prepare < ready
    assert execution == (DEVICE / 'out/build-support/run92/sources/xnu-source/bsd/kern/kern_exec.c').read_text()
    path = CURRENT / 'analysis/host-tests.json'
    tests = json.loads(path.read_text())
    tests.update(original_205_entries_and_content_preserved=True, two_exact_original_jobs_qualified=True,
                 actual_207_entry_policy_bootstrap_exercised=True, root_mode_size_readback_exercised=True,
                 migrated_marker_included=True, policy_and_vfs_failure_controls_exercised=True,
                 physical_write_policy_unchanged=True, setup_flags_not_added=True,
                 hardware_tested=False)
    path.write_text(json.dumps(tests, indent=2) + '\n')


if __name__ == '__main__':
    main()
