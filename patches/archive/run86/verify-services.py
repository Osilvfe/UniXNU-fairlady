import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/verify-services.py'
source = previous.read_text().replace('out/run85', 'out/run86').replace('out/run84', 'out/run85')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
analysis = DEVICE / 'out/run86-analysis'
for phase in ('console', 'probe', 'syscall'):
    assert '-DXNU_FAIRLADY_LSD_TRACE=1' in json.loads((analysis / f'{phase}-compile-command.json').read_text())
for relative in ('drivers/BootProgress/BootProgress.c', 'drivers/Display/UiProcessProbe.c',
                 'drivers/BootProgress/LsdTrace.h', 'out/run86-build/fairlady/xnu-source/bsd/dev/arm/systemcalls.c'):
    assert '#define XNU_FAIRLADY_LSD_TRACE 0' in (DEVICE / relative).read_text()
target = DEVICE / 'out/run86-build/fairlady/xnu-source'
subprocess.run(['git', 'apply', '--recount', '--reverse', '--check', '--unsafe-paths',
                '--directory=' + str(target), str(DEVICE / 'patches/run86/zzzp-fairlady-lsd-syscalls.patch')], check=True)
filelist = (DEVICE / 'out/run86-build/fairlady/kernel/link.filelist').read_text().splitlines()
assert filelist.count(str(DEVICE / 'out/run86-build/fairlady/kernel/systemcalls.o')) == 1
assert not any('/run69-' in value and value.endswith('/systemcalls.o') for value in filelist)
report_path = analysis / 'services-validation.json'
report = json.loads(report_path.read_text())
report.update(lsd_syscall_and_probe_opt_in_confirmed=True, lsd_defaults_off=True,
              original_syscall_source_patch_reverse_check=True, fresh_syscall_object_linked_once=True)
report_path.write_text(json.dumps(report, indent=2) + '\n')
