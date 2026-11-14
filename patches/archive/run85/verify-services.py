import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run85-analysis'
previous = DEVICE / 'patches/run82/verify-services.py'
source = previous.read_text().replace('out/run82', 'out/run85')
source = source.replace("(ANALYSIS / 'userclient-compile-command.json')",
                        "(DEVICE / 'out/run82-analysis/userclient-compile-command.json')")
source = source.replace('out/run85-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp',
                        'out/run82-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
for phase in ('console', 'probe'):
    command = json.loads((ANALYSIS / f'{phase}-compile-command.json').read_text())
    assert '-DXNU_FAIRLADY_UI_ROLE_PROBE=1' in command
for relative in ('drivers/Display/UiProcessProbe.c', 'drivers/BootProgress/BootProgress.c'):
    assert '#define XNU_FAIRLADY_UI_ROLE_PROBE 0' in (DEVICE / relative).read_text()
old = DEVICE / 'out/run84-build/fairlady/display/libNativeLegacyDisplay.late.a'
new = DEVICE / 'out/run85-build/fairlady/display/libNativeLegacyDisplay.late.a'
members = subprocess.check_output(['llvm-ar', 't', str(new)], text=True).splitlines()
assert len(members) == len(set(members)) == 5
unchanged = {}
for member in members:
    before = subprocess.check_output(['llvm-ar', 'p', str(old), member])
    after = subprocess.check_output(['llvm-ar', 'p', str(new), member])
    if member == 'UiProcessProbe.o':
        assert before != after
    else:
        assert before == after
        unchanged[member] = hashlib.sha256(after).hexdigest()
console_object = DEVICE / 'out/run85-build/fairlady/boot-progress/BootProgress.o'
imports = subprocess.check_output(['llvm-nm', '-u', str(console_object)], text=True)
assert not any(name in imports for name in ('_memset', '_memcpy', '_bzero', 'stack_chk', 'chkstk'))
(ANALYSIS / 'console-imports.txt').write_text(imports)
report = json.loads((ANALYSIS / 'services-validation.json').read_text())
report.update(role_probe_opt_in_confirmed=True, role_probe_default_off=True,
              original_backend_adapter_bridge_and_bindings_bytes_unchanged=unchanged,
              no_duplicate_archive_members=True, console_has_no_early_runtime_helpers=True)
(ANALYSIS / 'services-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
