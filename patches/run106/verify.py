import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run106'
PREVIOUS = DEVICE / 'out/current/run105'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img'


def digest(content):
    return hashlib.sha256(content).hexdigest()


def main():
    unpack = runpy.run_path(str(DEVICE / 'patches/run93/verify.py'))['unpack']
    template = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    baseline, shim, firmware, _, dtb, signature = template['unpack_baseline'](DEVICE / 'artifacts/firmware/run36-boot.img')
    raw, size, combined, actual_dtb = unpack(BOOT)
    header = bytearray(raw[:4096])
    header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    prefix = len(shim) + len(firmware)
    assert combined[:prefix] == shim + firmware
    previous_raw, _, previous_combined, _ = unpack(
        DEVICE / 'artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img')
    assert digest(previous_raw) == 'ae6b8ee70a16e03140c8f61844b8ca5eac76bfad6036c07abb684df43bbdbf00'
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run106-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'
        previous.write_bytes(previous_combined[prefix:])
        current = Path(temporary) / 'current.fat'
        current.write_bytes(combined[prefix:])
        assert current.stat().st_size == previous.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
        old_config = pack['read_fat_file'](previous, pack['CONFIG_PATH'])
        expected, _ = pack['append_kernel_args'](old_config, ['sheng-aks=1'], [])
        assert pack['read_fat_file'](current, pack['CONFIG_PATH']) == expected
    before = json.loads((PREVIOUS / 'prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256',
                 'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert before[name] == after[name]
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN106 / 21H461' in kernel and b'RUN105 / 21H461' not in kernel
    assert b'Native keystore RAM state service' in kernel and b'RAMOnlyStateCompatibility' in kernel
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected in source['source_sha256'].items():
        assert digest((DEVICE / name).read_bytes()) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        with Path(name).open('rb') as stream:
            assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    assert (OUTPUT / 'kernel/link.filelist').read_bytes() == (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_bytes()
    assert (OUTPUT / 'initial-var/FairladyInitialVarInput.h').read_bytes() == (PREVIOUS / 'build/fairlady/initial-var/FairladyInitialVarInput.h').read_bytes()
    assert (OUTPUT / 'display/libNativeLegacyDisplay.late.a').read_bytes() == (PREVIOUS / 'build/fairlady/display/libNativeLegacyDisplay.late.a').read_bytes()
    arguments = json.loads((ANALYSIS / 'kernel-link-command.json').read_text())
    assert sum(argument.endswith('/libAppleKeyStoreState.a') for argument in arguments) == 1
    assert not any('/keystore-events/' in argument for argument in arguments)
    layout = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
    native = (OUTPUT / 'kernel/kernel.macho').read_bytes()
    _, symbols = layout['macho'](native)
    assert all(name in symbols for name in ('_native_aks_encode_state', '_native_aks_state_enabled',
        '_native_aks_progress_line', '_native_keyevents_allocate', '_native_aks_lock_state'))
    assert any('AppleKeyStoreUserClient14externalMethod' in name for name in symbols)
    for name in ('console', 'keystore', 'packer'):
        filename, directory = {
            'console': ('console.patch', OUTPUT / 'boot-progress'),
            'keystore': ('keystore-state.patch', OUTPUT / 'keystore'),
            'packer': ('packer.patch', OUTPUT / 'adt')}[name]
        subprocess.run(['git', 'apply', '--reverse', '--check',
            '--directory=' + str(directory.relative_to(DEVICE)), str(Path(__file__).with_name(filename))], cwd=DEVICE, check=True)
    for directory, filename in ((DEVICE / 'patches/run106/upstream', 'keystore-state.patch'),
                                (PREVIOUS / 'build/fairlady/boot-progress', 'console.patch'),
                                (DEVICE / 'patches/run92', 'packer.patch')):
        subprocess.run(['git', 'apply', '--check', '--directory=' + str(directory.relative_to(DEVICE)),
            str(Path(__file__).with_name(filename))], cwd=DEVICE, check=True)
    console = (OUTPUT / 'boot-progress/BootProgress.c').read_text()
    assert 'enum { HUD_ROWS = 4 };' in console
    bridge = (OUTPUT / 'keystore/RamKeyStorePolicy.cpp').read_text()
    assert 'fairlady_ram_keystore_allowed((unsigned)requested, persistent, ephemeral,' in bridge
    assert 'sheng-aks-sls' not in bridge
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert all(value for key, value in host.items() if key != 'hardware_tested')
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    assert metadata['physical_store_writes_disabled'] and metadata['unchanged_firmware_chain']
    assert metadata['matched_userland_sha256'] == 'fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093'
    report = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel),
        source_kernel_sha256=digest(native), same_28_original_components=True,
        firmware_trust_adt_seed_preserved=True, only_new_boot_argument='sheng-aks=1',
        initial_var_208_and_display_archive_unchanged=True, four_row_hud_verified=True,
        old_periodic_stack_output_removed=True, actual_early_alignment_verified=True,
        upstream_ram_state_compatibility=True, secure_key_operations_available=False,
        hardware_sep_available=False, root_reflash_required=False, phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
