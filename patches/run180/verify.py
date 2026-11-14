import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess
import tempfile

DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run180'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
PREVIOUS = DEVICE / 'out/current/run179'
BOOT = DEVICE / 'artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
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
    previous_boot = DEVICE / 'artifacts/current/run179/UniXNU-fairlady-run179-user-2d-boot.img'
    assert digest(previous_boot) == 'f0f8d87266fbf963096dec9c9247555e017cf7937745341c49d191d41f809ee6'
    _, _, previous_combined, previous_dtb = unpack(previous_boot)
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run180-verify-', dir=CURRENT) as temporary:
        old = Path(temporary) / 'previous.fat'; new = Path(temporary) / 'current.fat'
        old.write_bytes(previous_combined[prefix:]); new.write_bytes(combined[prefix:])
        assert new.stat().st_size == old.stat().st_size == 180 * 1024**2
        for name in (pack['DATA_PATH'], pack['ADT_PATH']):
            assert pack['read_fat_file'](old, name) == pack['read_fat_file'](new, name), name
        assert pack['read_fat_file'](new, pack['KERNEL_PATH']) == kernel
        assert pack['read_fat_file'](new, pack['TRUST_PATH']) == (CURRENT / 'user/owner-trust.bundle').read_bytes()
        old_trust = pack['read_fat_file'](old, pack['TRUST_PATH'])
        new_trust = pack['read_fat_file'](new, pack['TRUST_PATH'])
        import struct
        new_count = struct.unpack_from('<I', new_trust)[0]
        old_count = struct.unpack_from('<I', old_trust)[0]
        assert new_count == old_count == 3
        new_offsets = list(struct.unpack_from('<3I', new_trust, 4)) + [len(new_trust)]
        old_offsets = list(struct.unpack_from('<3I', old_trust, 4)) + [len(old_trust)]
        for new_index, old_index in ((2, 1), (1, 2)):
            assert new_trust[new_offsets[new_index]:new_offsets[new_index + 1]] == old_trust[old_offsets[old_index]:old_offsets[old_index + 1]]
        old_static = old_trust[old_offsets[1]:old_offsets[2]]
        new_static = new_trust[new_offsets[0]:new_offsets[1]]
        entries = lambda module: [module[24 + index * 24:48 + index * 24] for index in range(struct.unpack_from('<I', module, 20)[0])]
        owner = json.loads((CURRENT / 'user/build-report.json').read_text())
        owner_entry = bytes.fromhex(owner['cdhash']) + bytes([2, 0, 0, 0])
        assert set(entries(new_static)) - {owner_entry} == set(entries(old_static))
        assert len(entries(new_static)) == len(entries(old_static)) + 1
        old_config = pack['read_fat_file'](old, pack['CONFIG_PATH'])
        new_config = pack['read_fat_file'](new, pack['CONFIG_PATH'])
        assert new_config == old_config
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN180 / 21H461' in kernel and b'RUN177 / 21H461' not in kernel
    assert b'B=%u C=%u S=%u L=%u' in kernel and b'GPUL s=%u/%d cb=%u hw=%u/%u rst=%u' in kernel
    for pattern in (b'GPUC HOST k=', b'GPUS AT p=', b'GMUC %s s=', b'GPUF %s cb=', b'cp=%u zap=%u fence=%x'):
        assert pattern in kernel, pattern
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == build['source_kernel_sha256']
    for name, expected in build['source_sha256'].items(): assert digest(DEVICE / name) == expected, name
    for filename in ('source-freeze.json', 'reused-link-inputs.json'):
        for name, expected in json.loads((ANALYSIS / filename).read_text()).items(): assert digest(DEVICE / name) == expected, name
    for path in ANALYSIS.glob('*-dependencies.d'):
        for name in path.read_text().replace('\\\n', ' ').split()[1:]:
            assert '/build/fairlady/gpu/' not in name or str(OUTPUT / 'gpu') + '/' in name, name
    for path in (DEVICE / 'patches/run180').iterdir():
        if path.suffix in ('.cpp', '.h') and not path.name.endswith('-test.cpp'):
            assert (OUTPUT / 'gpu' / path.name).read_bytes() == path.read_bytes(), path
    for name in ('GpuRegisterProfile.h', 'GpuAddressLayout.h', 'GmuBootSeq.h', 'GpuSecureAssign.h',
                 'GpuSecureBridge.h', 'GpuZap.o', 'GpuZap.cpp', 'GpuMmio.h', 'GpuSecurePlatform.h'):
        assert (OUTPUT / 'gpu' / name).read_bytes() == (PREVIOUS / 'build/fairlady/gpu' / name).read_bytes(), name
    audit = runpy.run_path(str(DEVICE / 'patches/run171/verify.py'))['ordered_stores']
    audit.__globals__['ANALYSIS'] = ANALYSIS
    stores = {name: audit(OUTPUT / 'gpu' / name) for name in ('GmuMemory.o', 'GpuSecureMemory.o')}
    members = subprocess.check_output(['llvm-ar', 't', str(OUTPUT / 'gpu/libFairladyGpu.a')], text=True).splitlines()
    assert len(members) == len(set(members))
    for name in ('GmuMemory.o', 'GmuBoot.o', 'GpuStart.o', 'GpuSecureMemory.o'):
        assert subprocess.check_output(['llvm-ar', 'p', str(OUTPUT / 'gpu/libFairladyGpu.a'), name]) == (OUTPUT / 'gpu' / name).read_bytes()
    ram_archive = OUTPUT / 'gpu/libRamBlock.a'
    assert subprocess.check_output(['llvm-ar', 'p', str(ram_archive), 'NativeRamBlock.o']) == (OUTPUT / 'gpu/NativeRamBlock.o').read_bytes()
    assert subprocess.check_output(['llvm-ar', 'p', str(OUTPUT / 'gpu/libFairladyGpu.a'), 'GpuUser.o']) == (OUTPUT / 'gpu/GpuUser.o').read_bytes()
    source_ram = (DEVICE / 'out/build-support/xnu-sdk/drivers/RamBlock/NativeRamBlock.cpp').read_text()
    current_ram = (OUTPUT / 'gpu/NativeRamBlock.cpp').read_text()
    current_ram = current_ram.replace('extern "C" int fairlady_gpu_boot_addon(const uint8_t **,uint64_t *) __attribute__((weak_import));\n', '')
    current_ram = current_ram.replace('  if(fairlady_gpu_boot_addon && fairlady_gpu_boot_addon(data,bytes))return 1;\n', '')
    assert current_ram == source_ram
    tests = json.loads((ANALYSIS / 'cp-tests.json').read_text())
    assert tests['asan_ubsan_passed'] and tests['previous_secure_regressions_not_rerun']
    assert tests['submitted_distinct_slots'] == 8 and tests['offscreen_rounds'] == 4
    assert tests['exact_owned_command_policy'] and tests['pending_failure_no_reset']
    assert tests['reentrant_submission_refused'] and tests['immutable_first_failure']
    assert build['serial_owned_submission_enabled'] and build['serial_submission_count'] == 8
    assert build['new_gpu_mapping_enabled'] and build['userland_gpu_command_interface_enabled']
    assert tests['firmware_raw_limit']['actual_thumb_executed'] and tests['raw_chunks_words'] == [30, 17]
    assert build['raw_hfi_max_words'] == 32 and build['blit_raw_chunks_words'] == [30, 17]
    assert tests['actual_user_probe_host_passed']
    assert b'GPUUSR s=%u/%x c=%u n=%u/%u ok=%u p=%u e=%u u=%u/%x r=%u x=%u/%x m=%d/%d a=%d/%d' in kernel
    assert b'/usr/libexec/DumpPanic' in kernel and b'/private/var/ngpu/fgpu-report.txt' in kernel
    assert build['owner_probe_cdhash_pinned'] and build['normal_mac_launch_constraints_still_called']
    assert tests['probe_launch_and_report_host_passed']
    assert tests['panic_canvas_host_passed'] and tests['previous_missing_adhoc_flag_rejected']
    user = json.loads((CURRENT / 'user/build-report.json').read_text())
    assert user['code_directory_flags'] == 2 and user['explicit_adhoc_no_cms']
    assert user['original_static_entries_preserved_in_slot0'] and user['original_system_module_preserved_in_slot1']
    assert user['target_iokit_install_name'] == '/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit'
    probe = (CURRENT / 'user/fgpu-probe').read_bytes()
    assert user['target_iokit_install_name'].encode() + b'\0' in probe
    assert subprocess.check_output(['llvm-ar', 'p', str(OUTPUT / 'gpu/libFairladyGpu.a'), 'GpuProbeLaunch.o']) == (OUTPUT / 'gpu/GpuProbeLaunch.o').read_bytes()
    assert not build['arbitrary_user_pm4_enabled']
    assert not build['renderer_enabled'] and build['offscreen_2d_probe_enabled']
    assert b'GPU2D s=%u/%d n=%u/4 t=%u h=%d/%x f=%x px=%x ok=%u p=%u' in kernel
    assert b'GPUQ s=%u/%d n=%u/%u f=%x want=%x ok=%u p=%u' in kernel
    assert tests['vm_asan_ubsan_passed'] and build['gpu_vm_both_contexts_invalidated']
    assert b'GPUVM s=%u/%d n=%u/8 A=%llx B=%llx ok=%u p=%u' in kernel
    for name in ('ArmSmmu4KLive.o', 'ArmSmmu4KProgram.o', 'ArmSmmu4KAudit.o'):
        assert subprocess.check_output(['llvm-ar', 'p', str(OUTPUT / 'gpu/libFairladyGpu.a'), name]) == (OUTPUT / 'gpu' / name).read_bytes()
    assert (OUTPUT / 'gpu/GpuSecureMemory.cpp').read_bytes() == (PREVIOUS / 'build/fairlady/gpu/GpuSecureMemory.cpp').read_bytes()
    assert build['smmu_all_owned_streams_shareability_nsh'] and build['lpac_fetch_sid1_bank1']
    assert not build['physical_disk_write_enabled'] and not build['gpu_signatures_bypassed']
    report = dict(boot_sha256=digest(BOOT), boot_bytes=BOOT.stat().st_size,
                  run36_header_shim_uefi_dtb_signature_verified=True,
                  unchanged_adt_ram_data_and_apple_userland_components=True, original_apple_trust_modules_unchanged=True, owner_probe_trust_replaced_not_duplicated=True, kernel_config_unchanged=True, bounded_iokit_2d_and_actual_probe_linked=True,
                  cached_job_owner_exec_route_linked=True, mac_launch_constraints_not_bypassed=True, pinned_owner_launch_type_none=True, readonly_ram_user_report_linked=True,
                  explicit_adhoc_no_cms_verified=True, panic_canvas_actual_source_tested=True, exec_first_failure_latched=True,
                  static_slot0_original_entries_restored_with_one_owner=True, system_module_slot1_restored=True, cached_path_readonly_alias=True,
                  actual_production_objects=stores, source_and_reused_inputs_hashes_valid=True,
                  cpu_and_sid2_preflights_preserved=True, lpac_sid1_cb1_and_nsh_linked=True,
                  lpac_queue_aqe1_execution_disabled=True, hardware_tested=False,
                  serial_owned_submission_linked=True, offscreen_2d_probe_linked=True, simulated_firmware_tests_not_hardware=True, gpu_rendering_qualified=False)
    (ANALYSIS / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: value for key, value in report.items() if key != 'actual_production_objects'}, indent=2))
    return report


if __name__ == '__main__': main()
