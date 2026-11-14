import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/build-source.py'
source = previous.read_text().replace('out/run85', 'out/run87').replace('out/run84', 'out/run86')
source = source.replace('Run85 source UI wait probe', 'Run87 source seeding activity')
builder = {'__file__': str(previous), '__name__': 'previous_source_builder'}
exec(compile(source, str(previous), 'exec'), builder)
original_run = builder['run']
ANALYSIS = builder['ANALYSIS']


def run(name, command, directory=DEVICE):
    if name in ('probe-compile', 'console-compile'):
        command += ['-DXNU_FAIRLADY_LSD_TRACE=1', '-DXNU_FAIRLADY_LSD_ACTIVITY=1']
    original_run(name, command, directory)


builder['run'] = run
builder['main']()
report_path = ANALYSIS / 'source-build.json'
report = json.loads(report_path.read_text())
report.update(lsd_activity_explicitly_enabled=True, warm_path_limit=512, live_path_limit=64,
              hard_path_limit=16, actual_syscall_thread_stack_limit=16, hud_rows=14,
              idle_hud_max_pixel_stores=376320, roles=['lsd', 'installd'],
              no_service_behavior_changes=True, run86_syscall_object_reused=True)
for relative in ('drivers/BootProgress/LsdTrace.h', 'drivers/BootProgress/LsdActivityTrace.h',
                 'out/run86-build/fairlady/xnu-source/bsd/dev/arm/systemcalls.c'):
    report['source_sha256'][relative] = builder['digest'](DEVICE / relative)
report_path.write_text(json.dumps(report, indent=2) + '\n')
