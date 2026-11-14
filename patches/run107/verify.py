import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run107'
PREVIOUS = DEVICE / 'out/current/run106'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img'


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    unpack = runpy.run_path(str(DEVICE / 'patches/run93/verify.py'))['unpack']
    template = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    baseline, shim, firmware, _, dtb, signature = template['unpack_baseline'](DEVICE / 'artifacts/firmware/run36-boot.img')
    raw, size, combined, actual_dtb = unpack(BOOT)
    header = bytearray(raw[:4096]); header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    prefix = len(shim) + len(firmware)
    assert combined[:prefix] == shim + firmware
    old_raw, _, old_combined, _ = unpack(DEVICE / 'artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img')
    assert digest(old_raw) == 'a1efb74ad3a8256bfa87563dc83a0a54b43c9b3acd4fd834173d83a1b1e376cd'
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run107-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'; previous.write_bytes(old_combined[prefix:])
        current = Path(temporary) / 'current.fat'; current.write_bytes(combined[prefix:])
        assert current.stat().st_size == previous.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
        expected, _ = pack['append_kernel_args'](pack['read_fat_file'](previous, pack['CONFIG_PATH']), ['fairlady-input=1'], [])
        assert pack['read_fat_file'](current, pack['CONFIG_PATH']) == expected
    before = json.loads((PREVIOUS / 'prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    assert set(after['components']) == set(before['components']) | {'com.apple.iokit.IOHIDFamily'}
    assert after['codeless_components'] == ['com.apple.iokit.IOHIDEventDriver']
    assert all(after['original_executable_sha256'][name] == expected for name, expected in before['original_executable_sha256'].items())
    assert after['original_executable_sha256']['com.apple.iokit.IOHIDFamily'] == '7e4c5104814f2e773d5be13d092dec53ee44ba5a61a81264b229780406e86b72'
    for name in ('early_security_initializers', 'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert before[name] == after[name]
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN107 / 21H461' in kernel and b'RUN106 / 21H461' not in kernel
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected in source['source_sha256'].items(): assert digest((DEVICE / name).read_bytes()) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        with Path(name).open('rb') as stream: assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    for name in ('kernel/link.filelist', 'initial-var/FairladyInitialVarInput.h', 'keystore/libAppleKeyStoreState.a'):
        assert (OUTPUT / name).read_bytes() == (PREVIOUS / 'build/fairlady' / name).read_bytes(), name
    old_display = PREVIOUS / 'build/fairlady/display/libNativeLegacyDisplay.late.a'
    new_display = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    members = subprocess.check_output(['llvm-ar', 't', new_display], text=True).splitlines()
    assert members == subprocess.check_output(['llvm-ar', 't', old_display], text=True).splitlines()
    for member in members:
        old = subprocess.check_output(['llvm-ar', 'p', old_display, member])
        new = subprocess.check_output(['llvm-ar', 'p', new_display, member])
        assert (old != new) if member == 'UiProcessProbe.o' else (old == new), member
    for filename, folder in (('console.patch', 'boot-progress'), ('quiet-probe.patch', 'display'), ('packer.patch', 'adt')):
        patch = Path(__file__).with_name(filename)
        for base, reverse in ((PREVIOUS / 'build/fairlady' / folder, []), (OUTPUT / folder, ['--reverse'])):
            subprocess.run(['git', 'apply', '--check', *reverse, '--directory=' + str(base.relative_to(DEVICE)), str(patch)], cwd=DEVICE, check=True)
    abi = runpy.run_path(str(Path(__file__).with_name('hid-abi.py')))
    _, qualified = abi['prepare'](reference=CURRENT / 'prelink/kernel.prelinked.macho', output=ANALYSIS / 'final-hid-abi')
    assert (ANALYSIS / 'final-hid-abi/OriginalHidDeviceABI.h').read_bytes() == (OUTPUT / 'input/OriginalHidDeviceABI.h').read_bytes()
    layout = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
    native = (OUTPUT / 'kernel/kernel.macho').read_bytes()
    _, symbols = layout['macho'](native)
    native_image = qualified['macho'](native)

    def read(address, length):
        offset = qualified['backed_offset'](native_image['segments'], address, length, len(native))
        return native[offset:offset + length]

    import struct
    table = struct.unpack('<207Q', read(symbols['__ZTV15FairladyButtons'] + 16, 207 * 8))
    own = set(json.loads((ANALYSIS / 'hid-abi.json').read_text())['owned_slots'])
    for index, address in enumerate(table):
        if index not in own: assert address == qualified['methods'][index], (index, hex(address))
    raw_object = (OUTPUT / 'input/FairladyButtons.o').read_bytes()
    late = (OUTPUT / 'input/FairladyButtons.late.o').read_bytes()
    for blob in (raw_object, late):
        image = qualified['macho'](blob)
        section = next(section for segment in image['segments'] for section in segment['sections'] if section['name'] == '__text')
        code = blob[section['fileoff']:section['fileoff'] + section['size']]
        if blob is raw_object: original_code = code
        else: assert original_code == code and not any(section['name'] == '__mod_init_func' for segment in image['segments'] for section in segment['sections'])
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert all(value for key, value in host.items() if key != 'hardware_tested')
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    assert metadata['physical_store_writes_disabled'] and metadata['unchanged_firmware_chain']
    assert metadata['matched_userland_sha256'] == 'fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093'
    report = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel), source_kernel_sha256=digest(native),
        original_28_components_preserved=True, original_hid_family_added_unchanged=True, native_event_driver_personalities_added=True,
        exact_final_207_slot_hid_abi_verified=True, owned_code_unchanged_by_late_registration=True,
        firmware_trust_adt_seed_preserved=True, keystore_and_initial_var_208_unchanged=True,
        only_new_boot_argument='fairlady-input=1', only_old_probe_member_changed_in_display_archive=True,
        old_sampling_workers_disabled=True, pmic_configuration_writes=False, touch_enabled=False, gpu_acceleration_enabled=False,
        four_row_hud_verified=True, actual_early_alignment_verified=True, root_reflash_required=False,
        phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
