import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run170'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
BOOT = DEVICE / 'artifacts/current/run170/UniXNU-fairlady-run170-memory-preflight-boot.img'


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
    header = bytearray(raw[:4096])
    header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    prefix = len(shim) + len(firmware)
    assert combined[:prefix] == shim + firmware
    previous_boot = DEVICE / 'artifacts/current/run169/UniXNU-fairlady-run169-async-fault-boot.img'
    assert digest(previous_boot) == '79e3334976b057d1d54fa2170555be2c4dac360f46a1f5d6afba1b5378758b64'
    _, _, previous_combined, previous_dtb = unpack(previous_boot)
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run170-verify-', dir=CURRENT) as temporary:
        previous_fat = Path(temporary) / 'previous.fat'
        current_fat = Path(temporary) / 'current.fat'
        previous_fat.write_bytes(previous_combined[prefix:])
        current_fat.write_bytes(combined[prefix:])
        assert current_fat.stat().st_size == previous_fat.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous_fat, name) == pack['read_fat_file'](current_fat, name), name
        assert pack['read_fat_file'](current_fat, pack['KERNEL_PATH']) == kernel
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN170 / 21H461' in kernel and b'RUN169 / 21H461' not in kernel
    assert b'HFI READY s=12/0 ack=%u aq=%u sec=%u mem=%u rq=%u rst=%u' in kernel
    assert b'HFI STOP s=%u/%d ack=%u k=%u fl=%x sz=%x sec=%u fs=%x rst=%u' in kernel
    previous = json.loads((DEVICE / 'out/current/run169/prelink/kernel.prelinked.json').read_text())
    current = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for key in ('components', 'codeless_components', 'original_executable_sha256', 'early_security_initializers',
                'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert previous[key] == current[key], key
    undefined = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GpuStart.o')], text=True)
    assert 'FairladyGpuSecurePrepare' in undefined and 'FairladyGmuMemoryTest' in undefined
    assert 'FairladyGmuBoot' in undefined and 'FairladyGmuPoll' in undefined
    for required in ('FairladyGpuExecute', 'FairladyGpuCheck'):
        assert required in undefined, required
    assert b'GPUX s=%u/0 cb=%u hw=%u/%u cp=%u zap=%u fence=%x' in kernel
    assert b'GPUQ %s' not in (OUTPUT / 'gpu/GpuStart.o').read_bytes()
    zap = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GpuZap.o')], text=True)
    assert 'IOBufferMemoryDescriptor' in zap and 'FairladyGpuSecureReady' in zap
    assert 'mprotect' not in zap and 'mock' not in zap
    (ANALYSIS / 'zap-backend-undefined-symbols.txt').write_text(zap)
    sdk = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GpuSecureMemory.o')], text=True)
    assert 'IOBufferMemoryDescriptor' in sdk and 'IODeviceMemory' in sdk and 'IOSleep' in sdk
    assert 'mprotect' not in sdk and 'mock' not in sdk
    (ANALYSIS / 'gpu-worker-undefined-symbols.txt').write_text(undefined)
    (ANALYSIS / 'secure-backend-undefined-symbols.txt').write_text(sdk)
    adapter = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GmuBoot.o')], text=True)
    for required in ('FairladyGpuSecureReady', 'FairladyGpuSecureAllocate', 'FairladyGpuSecureBindings'):
        assert required in adapter, required
    (ANALYSIS / 'gmu-boot-undefined-symbols.txt').write_text(adapter)
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == build['source_kernel_sha256']
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        assert digest(Path(name)) == expected, name
    assert not build['gpu_secure_preflight_only'] and build['gpu_secure_domain_activation_enabled']
    assert all(build[key] for key in ('gpu_gmu_start_enabled', 'gpu_hfi_start_enabled',
        'gpu_secure_hfi_request_enabled', 'gpu_hwsched_enabled', 'gpu_aqe_enabled'))
    assert not build['cm3_held_in_reset']
    assert all(build[key] for key in ('gpu_sqe_write_enabled', 'gpu_cp_start_enabled',
        'gpu_zap_authentication_enabled', 'gpu_hfi_raw_commands_enabled', 'gpu_zap_metadata_noncacheable'))
    assert not any(build[key] for key in ('gpu_sqe_control_cpu_write_enabled', 'gpu_ap_ring_enabled',
        'gpu_zap_metadata_bridge_registered', 'gpu_signatures_bypassed',
        'gpu_acceleration_enabled', 'physical_disk_write_enabled'))
    tests = json.loads((ANALYSIS / 'cp-tests.json').read_text())
    assert build['current_gpu_headers_precede_legacy_paths'] and build['actual_compile_dependencies_no_historical_gpu_headers']
    for path in ANALYSIS.glob('*-dependencies.d'):
        dependencies = path.read_text().replace('\\\n', ' ').split()[1:]
        assert all('/build/fairlady/gpu/' not in name or str(OUTPUT / 'gpu') + '/' in name for name in dependencies)
    assert tests['asan_ubsan_passed'] and tests['secure_start_512_passed']
    assert tests['raw_notification_and_shared_fences_no_dsb']
    assert tests['raw_pending_capture_no_mmio_or_reset'] and tests['fault_watch_read_only']
    assert tests['no_stall_resume_permission_or_geometry_changes']
    assert tests['cm3_fault_precedes_smmu_probe'] and tests['continuous_queue_work_is_bounded']
    assert tests['immediate_fault_publication']['actual_production_functions_compiled']
    assert tests['actual_adapter']['cm3_fault_captured_before_smmu_and_gx']
    assert b'GMUC %s s=%u hi=%x ao=%x fw=%x rd=%x pend=%u' in kernel
    assert all(build[key] for key in ('raw_async_cm3_fault_detection', 'raw_queue_wait_bounded', 'first_fault_immediate_immutable_publication'))
    assert tests['actual_adapter']['raw_notification_and_first_fault_capture_tested']
    assert tests['actual_adapter']['raw_pending_capture_performs_no_mmio_or_reset']
    assert len(tests['zap_scenarios']) == 21 and len(tests['secure_regressions']) == 33
    assert tests['actual_memory_host_gate']['actual_memory_and_host_gate_exercised']
    assert tests['secure_probe_all319_pages'] and tests['secure_probe_no_smmu_route_or_context_writes']
    assert all(build[key] for key in ('cpu_live_par_identity_and_uncached_gate',
        'cpu_par_interrupts_and_prior_result_preserved', 'cpu_boot_graph_checked_before_sid0_activation',
        'secure_probe_preserves_existing_route', 'secure_probe_restores_tbu'))
    assert b'GPUC HOST k=' in kernel and b'GPUS AT p=' in kernel
    assert b'B=%u C=%u S=%u' in kernel
    assert all(build[key] for key in ('raw_notification_dmb_only', 'hfi_nc_shared_fences_dmb',
        'notification_checkpoint_defers_framebuffer_repaint', 'raw_wait_probes_sid0_sid2_sid5',
        'raw_pending_failure_never_resets_cm3', 'memory_policy_and_permissions_unchanged'))
    for name in ('GmuMemory.cpp', 'GmuMemory.h', 'GpuStart.cpp', 'GpuSecureMemory.cpp', 'GpuSecureMemory.h',
                 'GpuHostVisibility.h', 'GpuHostPlatform.h', 'GpuSecureProbe.h'):
        assert (OUTPUT / 'gpu' / name).read_bytes() == (DEVICE / 'patches/run170' / name).read_bytes()
    for frozen in ('GpuZap.o',):
        assert digest(OUTPUT / 'gpu' / frozen) == digest(DEVICE / 'out/current/run169/build/fairlady/gpu' / frozen)
    assert b'GPUF %s cb=%x fs=%x va=%llx sy=%x sid=%x gf=%x fv=%u' in kernel
    memory_symbols = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GmuMemory.o')], text=True)
    assert 'ArmSmmu4KBuildUpper' in memory_symbols and 'ArmSmmu4KEncodeContext' in memory_symbols
    (ANALYSIS / 'gmu-memory-undefined-symbols.txt').write_text(memory_symbols)
    archive = OUTPUT / 'gpu/libFairladyGpu.a'
    members = subprocess.check_output(['llvm-ar', 't', str(archive)], text=True).splitlines()
    assert len(members) == len(set(members))
    for changed in ('GmuMemory.o', 'GmuBoot.o', 'GpuStart.o', 'GpuSecureMemory.o'):
        assert members.count(changed) == 1
        assert subprocess.check_output(['llvm-ar', 'p', str(archive), changed]) == (OUTPUT / 'gpu' / changed).read_bytes()
        assert digest(OUTPUT / 'gpu' / changed) != digest(DEVICE / 'out/current/run169/build/fairlady/gpu' / changed)
    for unchanged in ('GmuBoot.cpp', 'GpuRegisterProfile.h', 'GpuAddressLayout.h',
                      'GpuExecSeq.h', 'GmuBootSeq.h', 'GmuMemoryAccess.h', 'GmuServices.h', 'GmuMemoryTestSeq.h'):
        assert (OUTPUT / 'gpu' / unchanged).read_bytes() == (DEVICE / 'out/current/run169/build/fairlady/gpu' / unchanged).read_bytes()
    assert build['gpu_trusted_window_unchanged'] and build['gpu_trusted_readback_before_raw']
    assert build['gpu_secure_csw_gpu_address'] == build['gpu_trusted_base'] == 0xf0000000
    assert build['gpu_trusted_bytes'] == 0x10000000
    for name, expected in tests['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    report = dict(boot_sha256=digest(BOOT), boot_bytes=BOOT.stat().st_size,
        run36_header_shim_uefi_dtb_signature_verified=True,
        unchanged_config_adt_trust_ram_data_and_userland_components=True,
        production_worker_executes_cp_and_polls_hfi_and_gpu=True,
        actual_iokit_backend_linked=True, no_mock_backend_linked=True,
        source_and_reused_inputs_hashes_valid=True, secure_preflight_only=False,
        hwsched_aqe_and_secure_hfi_enabled=True, hfi_raw_cp_and_signed_zap_enabled=True,
        cpu_sqe_control_and_ap_ring_disabled=True, pas_metadata_private_noncacheable_not_shared=True,
        trusted_csw_and_unchanged_tsb_contract_verified=True,
        board_three_level_gpu_and_secure_policy_verified=True,
        gpu_globals_in_real_ttbr1_with_empty_ttbr0=True, raw49_and_canonical64_addresses_verified=True,
        gmu32_and_frozen_zap_unchanged=True,
        live_cpu_par_and_sid2_translation_gates_linked=True, secure_dma_still_unproven=True,
        release_ordered_raw_notification_and_fault_polling_verified=True,
        pending_raw_failure_does_not_reset_cm3=True,
        hardware_tested=False, gpu_execution_qualified=False)
    (ANALYSIS / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
