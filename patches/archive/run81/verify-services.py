import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run81-analysis'
previous_verifier = DEVICE / 'patches/run80/verify-sandbox.py'
verification = previous_verifier.read_text().replace('out/run80', 'out/run81')
verification = verification.replace("(ANALYSIS / 'mac-base-compile-command.json')",
                                    "(DEVICE / 'out/run80-analysis/mac-base-compile-command.json')")
exec(compile(verification, str(previous_verifier), 'exec'), {'__file__': str(previous_verifier)})
before = json.loads((DEVICE / 'out/run80-prelink/kernel.prelinked.json').read_text())
after = json.loads((DEVICE / 'out/run81-prelink/kernel.prelinked.json').read_text())
assert before['components'] == after['components']
assert before['early_security_initializers'] == after['early_security_initializers']
helper = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
native = (DEVICE / 'out/run81-build/fairlady/kernel/kernel.macho').read_bytes()
segments, symbols = helper['macho'](native)


def read(address, size):
    segment, = [segment for segment in segments if segment[0] <= address and address + size <= segment[0] + segment[3]]
    offset = segment[2] + address - segment[0]
    return native[offset:offset + size]


assert '_native_keyevents_started' in symbols and '_native_keyevents_open_refusals' in symbols
assert any('AppleKeyStore10gMetaClassE' in name for name in symbols)
assert not any('AppleKeyStoreUserClient' in name or 'native_aks_encode_state' in name for name in symbols)
table_address, = struct.unpack('<Q', read(symbols['_gIOKernelConfigTables'], 8))
table = read(table_address, 4096).split(b'\0')[0].decode()
assert table.count("'IOClass'         = AppleKeyStore;") == 1
assert "'IOMatchCategory' = FairladyKeyStoreEvents;" in table
assert "'IOClass'         = NativeWatchdogCompat;" in table
command = json.loads((ANALYSIS / 'catalog-compile-command.json').read_text())
assert '-DXNU_FAIRLADY_KEYSTORE_EVENTS=1' in command
watchdog_object = DEVICE / 'out/run81-build/fairlady/watchdog-compat/NativeWatchdogCompat.o'
imports = subprocess.check_output(['llvm-nm', '-u', str(watchdog_object)], text=True)
assert '__ZN15IORegistryEntry11setPropertyEPKcS1_' in imports
assert '__ZN12IOUserClient18clientHasPrivilegeEPvPKc' in imports
event_object = DEVICE / 'out/run81-build/fairlady/keystore-events/NativeKeyStoreEvents.o'
imports = subprocess.check_output(['llvm-nm', '-u', str(event_object)], text=True)
assert 'AppleKeyStoreUserClient' not in imports and 'native_aks_' not in imports
reused = json.loads((ANALYSIS / 'reused-link-inputs.json').read_text())
mac_object = str(DEVICE / 'out/run80-build/fairlady/kernel/mac_base.o')
assert reused[mac_object] == hashlib.sha256(Path(mac_object).read_bytes()).hexdigest()
result = {
    'original_sandbox_and_applematch_preserved': True, 'run80_registration_guard_object_reused': True,
    'actual_catalog_personality_verified': True, 'event_service_has_no_state_or_crypto_user_client': True,
    'watchdog_administrator_check_and_string_property_abi_present': True,
    'event_service_object_sha256': hashlib.sha256(event_object.read_bytes()).hexdigest(),
    'watchdog_object_sha256': hashlib.sha256(watchdog_object.read_bytes()).hexdigest(),
    'hardware_tested': False,
}
(ANALYSIS / 'services-validation.json').write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps(result, indent=2))
