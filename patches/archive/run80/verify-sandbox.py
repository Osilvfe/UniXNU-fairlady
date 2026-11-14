import hashlib
import json
from pathlib import Path
import struct
import sys

from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run80-analysis'
sys.path.insert(0, str(DEVICE / 'out/linux-controller/kits/XnuPrelink'))
from native_prelink import backed_offset, exports, macho, unserialize_xml


def digest(data):
    return hashlib.sha256(data).hexdigest()


original = (DEVICE / 'out/ipsw/21H461/kernelcache.decompressed').read_bytes()
candidate = (DEVICE / 'out/run80-prelink/kernel.prelinked.macho').read_bytes()
native = (DEVICE / 'out/run80-build/fairlady/kernel/kernel.macho').read_bytes()
assert digest(original) == 'f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7'
original_image, candidate_image = macho(original), macho(candidate)
slide = -0x1000000


def read(data, image, address, size):
    offset = backed_offset(image['segments'], address, size, len(data))
    return data[offset:offset + size]


def pointer(data, image, address):
    return struct.unpack('<Q', read(data, image, address, 8))[0]


def entries(data, image):
    segment = next(segment for segment in image['segments'] if segment['name'] == '__PRELINK_INFO')
    metadata = unserialize_xml(read(data, image, segment['va'], segment['filesize']))
    return {entry['CFBundleIdentifier']: entry for entry in metadata['_PrelinkInfoDictionary']}


before_entries, after_entries = entries(original, original_image), entries(candidate, candidate_image)
previous = json.loads((DEVICE / 'out/run79-prelink/kernel.prelinked.json').read_text())
report = json.loads((DEVICE / 'out/run80-prelink/kernel.prelinked.json').read_text())
added = sorted(set(report['components']) - set(previous['components']))
assert added == ['com.apple.kext.AppleMatch', 'com.apple.security.sandbox']
assert set(previous['components']) <= set(report['components'])
assert report['early_security_initializers'] == previous['early_security_initializers']
assert len(report['components']) == 28
text_hashes = {}
for identifier in added:
    entry = before_entries[identifier]
    module = macho(original, backed_offset(original_image['segments'], entry['_PrelinkExecutableLoadAddr'], 32, len(original)))
    text = next(segment for segment in module['segments'] if segment['name'] == '__TEXT_EXEC')
    before = read(original, original_image, text['va'], text['filesize'])
    after = read(candidate, candidate_image, text['va'] + slide, text['filesize'])
    assert before == after
    text_hashes[identifier] = {'bytes': len(after), 'sha256': digest(after)}
    for key in ('_PrelinkExecutableLoadAddr', '_PrelinkExecutableSourceAddr', '_PrelinkKmodInfo'):
        assert after_entries[identifier][key] == entry[key] + slide
sandbox = after_entries['com.apple.security.sandbox']
assert sandbox['AppleSecurityExtension'] is True and sandbox['OSBundleRequired'] == 'Root'
assert '_NativePrelinkEarlySecurityInit' not in sandbox
original_start = pointer(original, original_image, before_entries['com.apple.security.sandbox']['_PrelinkKmodInfo'] + 180)
assert pointer(candidate, candidate_image, sandbox['_PrelinkKmodInfo'] + 180) == original_start + slide
callback_slot = 0xfffffff007c02388
callback = pointer(original, original_image, callback_slot)
assert callback == 0xfffffff0069f6080
assert pointer(candidate, candidate_image, callback_slot + slide) == callback + slide
configuration = 0xfffffff006f8b958
policy_name = pointer(original, original_image, configuration)
assert read(original, original_image, policy_name, 8) == b'Sandbox\0'
assert pointer(candidate, candidate_image, configuration + slide) == policy_name + slide
operations = pointer(original, original_image, configuration + 32)
assert pointer(candidate, candidate_image, configuration + 32 + slide) == operations + slide
syscall = pointer(original, original_image, operations + 0x3a8)
assert syscall == 0xfffffff0069f7e50
assert pointer(candidate, candidate_image, operations + 0x3a8 + slide) == syscall + slide
engine = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
stub = 0xfffffff006a1cbe4
instructions = list(engine.disasm(read(original, original_image, stub, 12), stub))
assert [instruction.mnemonic for instruction in instructions] == ['adrp', 'ldr', 'br']
page = int(instructions[0].op_str.split('#')[-1], 0)
offset = int(instructions[1].op_str.split('#')[-1].strip(']'), 0)
register, = [address for address, names in exports(native, macho(native)).items() if '_mac_policy_register' in names]
assert pointer(candidate, candidate_image, page + offset + slide) == register
compile_command = json.loads((ANALYSIS / 'mac-base-compile-command.json').read_text())
assert '-DXNU_FAIRLADY_REQUIRE_SANDBOX=1' in compile_command
assert b'NativePrelink: required Sandbox policy not registered @%s:%d\0' in native
assert len(candidate) < 128 * 1024 * 1024
result = {
    'original_kernelcache_sha256': digest(original), 'candidate_sha256': digest(candidate),
    'added_components': added, 'component_count': len(report['components']), 'bindings': len(report['bindings']),
    'added_executable_bytes_unchanged': text_hashes,
    'real_sandbox_root_security_extension': True, 'original_kmod_callback_and_policy_syscall_rebound': True,
    'mac_policy_register_rebound_to_source_kernel': hex(register),
    'no_new_manual_security_initializer': True, 'source_registration_guard_enabled': True,
    'loader_128m_limit_met': True, 'hardware_tested': False,
}
(ANALYSIS / 'sandbox-validation.json').write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps(result, indent=2))
