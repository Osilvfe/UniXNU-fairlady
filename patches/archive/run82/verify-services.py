import hashlib
import json
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run82-analysis'
previous = DEVICE / 'patches/run80/verify-sandbox.py'
source = previous.read_text().replace('out/run80', 'out/run82')
source = source.replace("(ANALYSIS / 'mac-base-compile-command.json')",
                        "(DEVICE / 'out/run80-analysis/mac-base-compile-command.json')")
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
before = json.loads((DEVICE / 'out/run81-prelink/kernel.prelinked.json').read_text())
after = json.loads((DEVICE / 'out/run82-prelink/kernel.prelinked.json').read_text())
for key in ('components', 'early_security_initializers', 'original_executable_sha256'):
    assert before[key] == after[key]
helper = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
raw = (DEVICE / 'out/run82-build/fairlady/kernel/kernel.macho').read_bytes()
segments, symbols = helper['macho'](raw)
for name in ('_native_legacy_ios16_method', '_native_legacy_wire_progress_line',
             '_native_keyevents_started', '_native_keyevents_open_refusals'):
    assert name in symbols
assert not any('AppleKeyStoreUserClient' in name or 'native_aks_encode_state' in name for name in symbols)
command = json.loads((ANALYSIS / 'userclient-compile-command.json').read_text())
assert '-DXNU_FAIRLADY_DISPLAY_IOS16_ABI=1' in command
source = DEVICE / 'out/run82-build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp'
text = source.read_text()
assert '#define XNU_FAIRLADY_DISPLAY_IOS16_ABI 0' in text
assert 'native_sandbox_grant' in text and 'mac_iokit_check_open_service' in text
subprocess.run(['git', 'apply', '--reverse', '--check', str(DEVICE / 'patches/run82/zzzo-fairlady-ios16-display-wire.patch')],
               cwd=source.parents[2], check=True)
reused = json.loads((ANALYSIS / 'reused-link-inputs.json').read_text())
for name, expected in reused.items():
    with Path(name).open('rb') as stream:
        assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected
for relative in ('out/run80-build/fairlady/kernel/mac_base.o',
                 'out/run81-build/fairlady/kernel/KernelConfigTables.cpo',
                 'out/run81-build/fairlady/watchdog-compat/libWatchdogCompat.a',
                 'out/run81-build/fairlady/keystore-events/libAppleKeyStoreState.a'):
    assert str(DEVICE / relative) in reused
build = json.loads((ANALYSIS / 'source-build.json').read_text())
for name, expected in build['source_sha256'].items():
    assert hashlib.sha256((DEVICE / name).read_bytes()).hexdigest() == expected
report = {
    'source_display_wire_adapter_enabled': True, 'default_off': True,
    'original_mobile_graphics_and_surface_executable_hashes_unchanged': True,
    'original_sandbox_and_applematch_preserved': True, 'run81_services_catalog_reused': True,
    'no_keystore_state_substitute': True, 'source_patch_reverse_check': True,
    'all_reused_inputs_revalidated': True, 'current_source_hashes_match_build': True, 'hardware_tested': False,
}
(ANALYSIS / 'services-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
