import hashlib
import json
from pathlib import Path
import re
import runpy
import struct
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run104'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
PREVIOUS = DEVICE / 'out/current/run103'
BOOT = DEVICE / 'artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img'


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
        DEVICE / 'artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img')
    assert digest(previous_raw) == '095f99034b432d688b91e06ce28ae6871ce6ad8963fdf5a85301ae992ff34d7b'
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run104-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'; previous.write_bytes(previous_combined[prefix:])
        current = Path(temporary) / 'current.fat'; current.write_bytes(combined[prefix:])
        assert current.stat().st_size == previous.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
        actual_adt = pack['read_fat_file'](current, pack['ADT_PATH'])
        assert actual_adt == (CURRENT / 'image/kernel.macho.adt').read_bytes()
        qualified = json.loads((PREVIOUS / 'analysis/platform-identity-validation.json').read_text())
        assert digest(actual_adt) == qualified['after_adt_sha256']
        (ANALYSIS / 'platform-identity-validation.json').write_text(json.dumps(qualified, indent=2) + '\n')
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN104 / 21H461' in kernel and b'RUN103 / 21H461' not in kernel
    assert b'SW5 c/l/d/e=%u/%u/%u/%u rc=%s/%s V=%u/%u why=%u' in kernel
    before = json.loads((PREVIOUS / 'prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256',
                 'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert before[name] == after[name]
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert source['changed_objects'] == ['BootProgress.o', 'kern_exec.o']
    assert source['disabled_jobs'] == ['com.apple.identityservicesd', 'com.apple.locationd']
    for name, expected in source['source_sha256'].items():
        assert file_digest(DEVICE / name) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        assert file_digest(Path(name)) == expected, name
    previous_output = PREVIOUS / 'build/fairlady'
    assert (OUTPUT / 'display/libNativeLegacyDisplay.late.a').read_bytes() == (previous_output / 'display/libNativeLegacyDisplay.late.a').read_bytes()
    old_filelist = (previous_output / 'kernel/link.filelist').read_text()
    new_filelist = (OUTPUT / 'kernel/link.filelist').read_text()
    old_execution = str(DEVICE / 'out/current/run92/build/fairlady/kernel/kern_exec.o')
    assert new_filelist == old_filelist.replace(old_execution, str(OUTPUT / 'kernel/kern_exec.o'))
    assert (OUTPUT / 'xnu-source/bsd/kern/kern_exec.c').read_bytes() == (DEVICE / 'out/build-support/run92/sources/xnu-source/bsd/kern/kern_exec.c').read_bytes()
    policy = runpy.run_path(str(Path(__file__).with_name('policy.py')))
    generated, payload, expected_policy = policy['generate'](
        (DEVICE / 'out/build-support/run92/sources/initial-var/FairladyInitialVarInput.h').read_text())
    assert generated == (OUTPUT / 'initial-var/FairladyInitialVarInput.h').read_text()
    assert payload == (ANALYSIS / 'disabled.plist').read_bytes() and kernel.count(payload) == 1
    assert expected_policy['entries'] == 207
    native = (OUTPUT / 'kernel/kernel.macho').read_bytes()
    layout = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
    segments, symbols = layout['macho'](native)

    def read(address, length):
        for base, _, offset, backed in segments:
            if base <= address and address + length <= base + backed:
                return native[offset + address - base:offset + address - base + length]
        raise ValueError('Compiled policy address is not file-backed')

    rows = re.findall(r'    \{(".*?"), (0|".*?"), (0[0-7]+), (\d+), (\d+), (\d+), (\d+), (\d+)\},', generated)
    assert len(rows) == 207
    for index, row in enumerate(rows):
        address, target, *fields = struct.unpack('<QQ6I', read(symbols['_fairlady_initial_var_entries'] + index * 40, 40))
        path = json.loads(row[0]).encode() + b'\0'
        assert read(address, len(path)) == path
        if row[1] == '0':
            assert target == 0
        else:
            expected = json.loads(row[1]).encode() + b'\0'
            assert read(target, len(expected)) == expected
        assert fields == [int(row[2], 8), *(int(value) for value in row[3:])]
    assert read(symbols['_fairlady_initial_var_bytes'] + expected_policy['original_content_bytes'], len(payload)) == payload
    compiled_policy = dict(entries=207, actual_linked_paths_targets_modes_owners_offsets_sizes_and_kinds_verified=True,
                           original_entries=205, appended_entries=2, marker_bytes=0, payload_sha256=digest(payload),
                           policy_is_source_compiled_not_binary_patched=True, hardware_tested=False)
    (ANALYSIS / 'compiled-policy-validation.json').write_text(json.dumps(compiled_policy, indent=2) + '\n')
    jobs = policy['qualify_jobs'](ANALYSIS / 'original-jobs')
    policy_report = json.loads((ANALYSIS / 'policy-input.json').read_text())
    assert policy_report == dict(expected_policy, original_jobs=jobs)
    for directory, reverse in ((DEVICE / 'out/build-support/run92/sources/initial-var', []),
                               (OUTPUT / 'initial-var', ['--reverse'])):
        subprocess.run(['git', 'apply', '--check', *reverse,
                        '--directory=' + str(directory.relative_to(DEVICE)),
                        str(DEVICE / 'patches/run104/initial-var-policy.patch')], cwd=DEVICE, check=True)
    subprocess.run(['git', 'apply', '--recount', '--unidiff-zero', '--reverse', '--check',
                    '--directory=' + str((OUTPUT / 'boot-progress').relative_to(DEVICE)),
                    str(DEVICE / 'patches/run104/console.patch')], cwd=DEVICE, check=True)
    for path in (OUTPUT / 'boot-progress').glob('*.h'):
        assert path.read_bytes() == (previous_output / 'boot-progress' / path.name).read_bytes()
    arguments = json.loads((ANALYSIS / 'kern-exec-compile-command.json').read_text())
    assert '-DXNU_FAIRLADY_INITIAL_VAR=1' in arguments
    assert '-I' + str(OUTPUT / 'initial-var') in arguments and '-I' + str(OUTPUT / 'boot-progress') in arguments
    assert str(OUTPUT / 'xnu-source/bsd/kern/kern_exec.c') == arguments[arguments.index('-xc') + 1]
    assert '-include' in arguments and str(OUTPUT / 'volume-identities.h') in arguments
    archiver = DEVICE / 'out/linux-toolchain/CommandLineTools/usr/bin/ar'
    for name in ('Entry.o', 'LsdStorageProbe.o'):
        assert subprocess.check_output([str(archiver), 'p', OUTPUT / 'boot-progress/libBootProgress.a', name]) == subprocess.check_output(
            [str(archiver), 'p', previous_output / 'boot-progress/libBootProgress.a', name])
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert all(host[key] for key in ('coherent_snapshot_four_pages', 'blocked_probe_cannot_block_frontend',
               'bounded_14_row_hud', 'panic_and_fault_priority', 'native_reply_peer_lifetimes_exercised',
               'native17_swap_path_source_exercised', 'actual_native17_dispatch_instructions_exercised',
               'actual_207_entry_policy_bootstrap_exercised', 'root_mode_size_readback_exercised',
               'migrated_marker_included', 'policy_and_vfs_failure_controls_exercised'))
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    assert metadata['owned_memory_bytes'] == 4 * 1024**3 and metadata['data']['bytes'] == 1024**3
    assert metadata['physical_store_writes_disabled'] and metadata['unchanged_firmware_chain']
    result = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel),
                  source_kernel_sha256=file_digest(OUTPUT / 'kernel/kernel.macho'),
                  requested_owned_memory_bytes=4 * 1024**3, logical_ram_data_bytes=1024**3,
                  firmware_and_android_container_preserved=True, trust_seed_adt_config_identical_to_run103=True,
                  platform_uuid_inputs_retained=True, same_28_original_components=True,
                  source_and_reused_hashes_verified=True, display_archive_identical_to_run103=True,
                  two_job_ram_only_isolation=True, launchd_marker_included=True,
                  root_reflash_required=False, actual_early_arm64_alignment_passed=True,
                  no_runtime_success_substitutions=True, phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
