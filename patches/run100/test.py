import json
from pathlib import Path
import runpy
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run100'


def main():
    previous = DEVICE / 'patches/run99/test.py'
    source = previous.read_text().replace('out/current/run99', 'out/current/run100').replace('RUN99', 'RUN100')
    namespace = {'__file__': str(previous), '__name__': 'run99_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    prefix = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-ui-probe.py'))['PREFIX']
    probe = (CURRENT / 'build/fairlady/display/UiProcessProbe.c').read_text()
    body = probe[probe.index('struct proc;'):]
    with tempfile.TemporaryDirectory(prefix='fairlady-run100-') as temporary:
        flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-pthread',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_PROFILED=1', '-DXNU_FAIRLADY_UI_NETWORK_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_POST_UUID=1']
        execute(Path(temporary), 'post-uuid', prefix + body + Path(__file__).with_name('probe-test.c').read_text(), flags)
    path = CURRENT / 'analysis/host-tests.json'
    report = json.loads(path.read_text())
    report.update(post_uuid_roles_exercised=True, post_uuid_overrides_all_inherited_role_modes=True)
    path.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
