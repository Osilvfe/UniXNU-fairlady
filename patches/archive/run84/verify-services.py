import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run84-analysis'
previous = DEVICE / 'patches/run82/verify-services.py'
source = previous.read_text().replace('out/run82', 'out/run84')
source = source.replace("(ANALYSIS / 'userclient-compile-command.json')",
                        "(DEVICE / 'out/run82-analysis/userclient-compile-command.json')")
source = source.replace('out/run84-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp',
                        'out/run82-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
command = json.loads((ANALYSIS / 'console-compile-command.json').read_text())
assert '-DXNU_FAIRLADY_SCANOUT_HUD=1' in command
console = (DEVICE / 'drivers/BootProgress/BootProgress.c').read_text()
assert '#define XNU_FAIRLADY_SCANOUT_HUD 0' in console
old = DEVICE / 'out/run83-build/fairlady/display/libNativeLegacyDisplay.late.a'
new = DEVICE / 'out/run84-build/fairlady/display/libNativeLegacyDisplay.late.a'
members = subprocess.check_output(['llvm-ar', 't', str(new)], text=True).splitlines()
assert len(members) == len(set(members)) == 5
unchanged = {}
for member in ('NativeLegacyDisplay.late.o', 'original-bindings.o', 'UiProcessProbe.o'):
    before = subprocess.check_output(['llvm-ar', 'p', str(old), member])
    after = subprocess.check_output(['llvm-ar', 'p', str(new), member])
    assert before == after
    unchanged[member] = hashlib.sha256(after).hexdigest()
console_object = DEVICE / 'out/run84-build/fairlady/boot-progress/BootProgress.o'
imports = subprocess.check_output(['llvm-nm', '-u', str(console_object)], text=True)
assert not any(name in imports for name in ('_memset', '_memcpy', '_bzero', 'stack_chk', 'chkstk'))
(ANALYSIS / 'console-imports.txt').write_text(imports)
report = json.loads((ANALYSIS / 'services-validation.json').read_text())
report.update(hud_opt_in_confirmed=True, hud_default_off=True,
              gop_backend_bindings_and_process_probe_bytes_unchanged=unchanged,
              no_duplicate_archive_members=True, console_has_no_early_runtime_helpers=True)
(ANALYSIS / 'services-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
