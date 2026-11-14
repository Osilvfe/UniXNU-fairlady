import json
from pathlib import Path
import shutil


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/build-source.py'
source = previous.read_text().replace('out/run85', 'out/run86').replace('out/run84', 'out/run85')
source = source.replace('Run85 source UI wait probe', 'Run86 source LSD diagnostic')
builder = {'__file__': str(previous), '__name__': 'previous_source_builder'}
exec(compile(source, str(previous), 'exec'), builder)
original_run = builder['run']
ANALYSIS, OUTPUT, BASE = builder['ANALYSIS'], builder['OUTPUT'], builder['BASE']


def run(name, command, directory=DEVICE):
    if name in ('probe-compile', 'console-compile'):
        command += ['-DXNU_FAIRLADY_LSD_TRACE=1']
    if name == 'kernel-link':
        relative = 'bsd/dev/arm/systemcalls.c'
        original = DEVICE / 'out/run69-build/fairlady/tree/.cache/xnu-work' / relative
        target = OUTPUT / 'xnu-source' / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(original, target)
        original_run('syscall-patch', ['git', 'apply', '--recount', '--unsafe-paths',
                                      '--directory=' + str(OUTPUT / 'xnu-source'),
                                      str(DEVICE / 'patches/run86/zzzp-fairlady-lsd-syscalls.patch')])
        record = json.loads((BASE / 'bsd/DEVELOPMENT/systemcalls.o.json').read_text().strip().rstrip(','))
        compile_command = list(record['arguments'])
        compile_command[compile_command.index(record['file'])] = str(target)
        compile_command[compile_command.index('-o') + 1] = str(OUTPUT / 'kernel/systemcalls.o')
        compile_command += ['-DXNU_FAIRLADY_LSD_TRACE=1']
        original_run('syscall-compile', compile_command, BASE / 'bsd/DEVELOPMENT')
        filelist = Path(command[command.index('-filelist') + 1])
        objects = filelist.read_text().splitlines()
        old = str(BASE / 'bsd/DEVELOPMENT/systemcalls.o')
        assert objects.count(old) == 1
        objects[objects.index(old)] = str(OUTPUT / 'kernel/systemcalls.o')
        filelist.write_text('\n'.join(objects) + '\n')
    original_run(name, command, directory)


builder['run'] = run
builder['main']()
report_path = ANALYSIS / 'source-build.json'
report = json.loads(report_path.read_text())
report.update(lsd_trace_explicitly_enabled=True, path_capture_limit=512, no_service_behavior_changes=True,
              idle_hud_max_pixel_stores=376320, roles=['lsd', 'containermanagerd', 'SpringBoard'],
              original_display_backend_adapter_and_bridge_reused=True)
for relative in ('drivers/BootProgress/LsdTrace.h', 'out/run86-build/fairlady/xnu-source/bsd/dev/arm/systemcalls.c',
                 'patches/run86/zzzp-fairlady-lsd-syscalls.patch'):
    report['source_sha256'][relative] = builder['digest'](DEVICE / relative)
report_path.write_text(json.dumps(report, indent=2) + '\n')
