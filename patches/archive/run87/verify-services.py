import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/verify-services.py'
source = previous.read_text().replace('out/run85', 'out/run87').replace('out/run84', 'out/run86')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
analysis = DEVICE / 'out/run87-analysis'
for phase in ('console', 'probe'):
    command = json.loads((analysis / f'{phase}-compile-command.json').read_text())
    assert '-DXNU_FAIRLADY_LSD_TRACE=1' in command and '-DXNU_FAIRLADY_LSD_ACTIVITY=1' in command
    relative = 'drivers/BootProgress/BootProgress.c' if phase == 'console' else 'drivers/Display/UiProcessProbe.c'
    assert '#define XNU_FAIRLADY_LSD_ACTIVITY 0' in (DEVICE / relative).read_text()
objects = (DEVICE / 'out/run87-build/fairlady/kernel/link.filelist').read_text().splitlines()
assert objects.count(str(DEVICE / 'out/run86-build/fairlady/kernel/systemcalls.o')) == 1
report_path = analysis / 'services-validation.json'
report = json.loads(report_path.read_text())
report.update(lsd_activity_default_off_and_opt_in_verified=True, run86_syscall_object_reused_once=True,
              no_new_syscall_binary_patches=True, original_display_objects_preserved=True)
report_path.write_text(json.dumps(report, indent=2) + '\n')
