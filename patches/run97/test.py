import json
from pathlib import Path
import runpy
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run97'


def main():
    previous = DEVICE / 'patches/run96/test.py'
    source = previous.read_text().replace('out/current/run96', 'out/current/run97').replace('RUN96', 'RUN97')
    namespace = {'__file__': str(previous), '__name__': 'run96_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    prefix = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-ui-probe.py'))['PREFIX']
    old = 'uint32_t proc_getuid(struct proc *process){(void)process;return 501;}'
    assert prefix.count(old) == 1
    prefix = prefix.replace(old, 'uint32_t proc_getuid(struct proc *process){return process->pid == 60 ? 0 : 501;}')
    probe = (CURRENT / 'build/fairlady/display/UiProcessProbe.c').read_text()
    body = probe[probe.index('struct proc;'):]
    with tempfile.TemporaryDirectory(prefix='fairlady-run97-') as temporary:
        flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-pthread',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_PROFILED=1']
        execute(Path(temporary), 'profiled', prefix + body + Path(__file__).with_name('probe-test.c').read_text(), flags)
    path = CURRENT / 'analysis/host-tests.json'
    report = json.loads(path.read_text())
    report.update(profiled_mode_exercised=True, root_and_mobile_cfprefsd_not_mixed=True,
                  preferences_selection_stable_for_four_pages=True)
    path.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
