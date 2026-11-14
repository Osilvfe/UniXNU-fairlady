import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
import sys
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run103'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img'
PREVIOUS = DEVICE / 'out/current/run102'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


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
    previous_raw, _, previous_combined, previous_dtb = unpack(
        DEVICE / 'artifacts/current/run102/UniXNU-fairlady-run102-mach-peers-boot.img')
    assert digest(previous_raw) == '783be3b82d8ff2f0afdbd307f723fa511c58d2f4d7db108233626a10b1377ade'
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run103-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'; previous.write_bytes(previous_combined[prefix:])
        current = Path(temporary) / 'current.fat'; current.write_bytes(combined[prefix:])
        assert current.stat().st_size == previous.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
        before_tree = pack['read_fat_file'](previous, pack['ADT_PATH'])
        after_tree = pack['read_fat_file'](current, pack['ADT_PATH'])
        assert after_tree == (CURRENT / 'image/kernel.macho.adt').read_bytes() == before_tree
        qualified = json.loads((PREVIOUS / 'analysis/platform-identity-validation.json').read_text())
        assert digest(after_tree) == qualified['after_adt_sha256']
        (ANALYSIS / 'platform-identity-validation.json').write_text(json.dumps(qualified, indent=2) + '\n')
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN103 / 21H461' in kernel and b'RUN102 / 21H461' not in kernel
    assert b'alive=%llx RAM=%llu/%lluM p=%x' in kernel
    before = json.loads((PREVIOUS / 'prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256'):
        assert before[name] == after[name]
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert source['display_roles'] == ['SpringBoard', 'chronod', 'liveactivitiesd']
    for name in ('console', 'probe'):
        arguments = json.loads((ANALYSIS / (name + '-compile-command.json')).read_text())
        assert '-DXNU_FAIRLADY_UI_REPLY_PEER=1' in arguments
        assert '-DXNU_FAIRLADY_UI_MACH_PEER=1' in arguments
        assert '-DXNU_FAIRLADY_UI_CHRONO_CHAIN=1' in arguments and '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1' in arguments
    for name, expected in source['source_sha256'].items():
        assert file_digest(DEVICE / name) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        assert file_digest(Path(name)) == expected, name
    output = CURRENT / 'build/fairlady'
    previous_output = PREVIOUS / 'build/fairlady'
    assert (output / 'kernel/link.filelist').read_bytes() == (previous_output / 'kernel/link.filelist').read_bytes()
    subprocess.run(['git', 'apply', '--recount', '--unidiff-zero', '--reverse', '--check',
                    '--directory=' + str((output / 'boot-progress').relative_to(DEVICE)),
                    str(DEVICE / 'patches/run103/console.patch')], cwd=DEVICE, check=True)
    for directory, reverse in ((previous_output / 'display', []), (output / 'display', ['--reverse'])):
        subprocess.run(['git', 'apply', '--check', *reverse,
                        '--directory=' + str(directory.relative_to(DEVICE)),
                        str(DEVICE / 'patches/run103/reply-peers.patch')], cwd=DEVICE, check=True)
    for name in ('swap-path.patch', 'native-wire.patch'):
        for directory, reverse in ((CURRENT / 'before', []), (output / 'display', ['--reverse'])):
            subprocess.run(['git', 'apply', '--check', *reverse,
                            '--directory=' + str(directory.relative_to(DEVICE)),
                            str(DEVICE / 'patches/run103' / name)], cwd=DEVICE, check=True)
    for header in (output / 'boot-progress').glob('*.h'):
        assert header.read_bytes() == (previous_output / 'boot-progress' / header.name).read_bytes()
    archiver = DEVICE / 'out/linux-toolchain/CommandLineTools/usr/bin/ar'
    archive = output / 'boot-progress/libBootProgress.a'
    previous_archive = previous_output / 'boot-progress/libBootProgress.a'
    members = [name for name in subprocess.check_output([str(archiver), 't', archive], text=True).splitlines()
               if not name.startswith('__.SYMDEF')]
    assert members == ['BootProgress.o', 'Entry.o', 'LsdStorageProbe.o']
    for name in ('Entry.o', 'LsdStorageProbe.o'):
        assert subprocess.check_output([str(archiver), 'p', archive, name]) == subprocess.check_output(
            [str(archiver), 'p', previous_archive, name])
    display = output / 'display/libNativeLegacyDisplay.late.a'
    previous_display = previous_output / 'display/libNativeLegacyDisplay.late.a'
    members = [name for name in subprocess.check_output([str(archiver), 't', display], text=True).splitlines()
               if not name.startswith('__.SYMDEF')]
    assert len(members) == len(set(members)) and members.count('UiProcessProbe.o') == 1
    assert members == [name for name in subprocess.check_output([str(archiver), 't', previous_display], text=True).splitlines()
                       if not name.startswith('__.SYMDEF')]
    for name in members:
        actual = subprocess.check_output([str(archiver), 'p', display, name])
        if name in ('UiProcessProbe.o', 'FairladyDisplay.o', 'Native17Wire.o'):
            assert actual == (output / 'display' / name).read_bytes()
        else:
            assert actual == subprocess.check_output([str(archiver), 'p', previous_display, name]), name
    sys.path.insert(0, str(DEVICE / 'out/linux-controller/kits/XnuPrelink'))
    from native_prelink import macho
    def text_section(raw):
        section = next(section for segment in macho(raw)['segments'] for section in segment['sections']
                       if section['name'] == '__text')
        return raw[section['fileoff']:section['fileoff'] + section['size']]
    old_adapter = subprocess.check_output([str(archiver), 'p', previous_display, 'FairladyDisplay.o'])
    old_text = text_section(old_adapter)
    control_text = text_section((output / 'display/FairladyDisplay.control.o').read_bytes())
    assert len(old_text) == len(control_text)
    differences = [offset for offset in range(0, len(old_text), 4)
                   if old_text[offset:offset + 4] != control_text[offset:offset + 4]]
    assert differences == [0xfa0]
    before_line, = struct.unpack_from('<I', old_text, differences[0])
    after_line, = struct.unpack_from('<I', control_text, differences[0])
    assert before_line & 0xffe0001f == after_line & 0xffe0001f == 0x5280000f
    assert ((before_line >> 5) & 0xffff, (after_line >> 5) & 0xffff) == (258, 281)
    control_report = dict(original_text_sha256=digest(old_text), disabled_observer_text_sha256=digest(control_text),
                          differing_instruction_offset=hex(differences[0]), old_panic_source_line=258, new_panic_source_line=281,
                          all_other_machine_code_bytes_identical=True, object_bytes_modified=False)
    (ANALYSIS / 'adapter-observer-validation.json').write_text(json.dumps(control_report, indent=2) + '\n')
    for name in ('adapter', 'wire'):
        arguments = json.loads((ANALYSIS / (name + '-compile-command.json')).read_text())
        assert '-DXNU_FAIRLADY_SWAP_PATH=1' in arguments
    imports = subprocess.check_output(['llvm-nm', '-u', str(output / 'display/UiProcessProbe.o')], text=True)
    assert '_ipc_port_translate_receive' in imports and '_ipc_special_reply_get_pid_locked' in imports
    assert b'SW5 c/l/d/e=%u/%u/%u/%u rc=%s/%s V=%u/%u why=%u' in kernel
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert host['expected_native_platform_uuid'] == qualified['expected_native_platform_uuid']
    assert qualified['expected_native_platform_uuid'].encode() not in kernel
    assert all(host[key] for key in ('coherent_snapshot_four_pages', 'blocked_probe_cannot_block_frontend',
                                     'bounded_14_row_hud', 'panic_and_fault_priority', 'actual_ram_row_not_hardcoded',
                                     'display_roles_selected_with_lsd_macros_enabled', 'data_space_and_io_visible',
                                     'chrono_chain_roles_exercised', 'chrono_chain_overrides_all_inherited_role_modes',
                                     'native_platform_uuid_source_exercised', 'mach_peer_lifetimes_and_errors_exercised',
                                     'mach_peer_frontend_does_not_lookup_ports', 'native_reply_peer_lifetimes_exercised',
                                     'native17_swap_path_source_exercised', 'actual_native17_dispatch_instructions_exercised'))
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    assert metadata['owned_memory_bytes'] == 4 * 1024**3 and metadata['data']['bytes'] == 1024**3
    assert metadata['physical_store_writes_disabled'] and metadata['unchanged_firmware_chain']
    result = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel),
                  requested_owned_memory_bytes=4 * 1024**3, logical_ram_data_bytes=1024**3,
                  firmware_and_android_container_preserved=True, trust_seed_adt_config_identical_to_run102=True,
                  platform_uuid_inputs_retained=True, same_28_original_components=True, mach_peer_observation=True, native_special_reply_peer=True, native17_swap_path_observation=True,
                  source_and_reused_hashes_verified=True, only_three_display_observer_members_changed=True, original_backend_and_bindings_unchanged=True,
                  disabled_adapter_control_differs_only_in_panic_source_line=True,
                  root_reflash_required=False, actual_early_arm64_alignment_passed=True,
                  native_platform_uuid_inputs_verified=True, no_runtime_success_substitutions=True,
                  phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
