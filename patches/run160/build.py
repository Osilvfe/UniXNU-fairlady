import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import sys


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run160'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run113/build/fairlady'
SDK = DEVICE / 'out/build-support/xnu-sdk'
BOOT = DEVICE / 'artifacts/current/run160/UniXNU-fairlady-run160-sqe-readback-boot.img'
ADRENO = DEVICE.parent / 'NativeAdreno-fairlady'
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def qualify():
    abi = runpy.run_path(str(DEVICE / 'patches/run107/hid-abi.py'))
    source, namespace = abi['prepare'](reference=DEVICE / 'out/current/run107/prelink/kernel.prelinked.macho',
                                       output=OUTPUT / 'touch')
    start = source.index("obj=OUT/'NativeHidInput.o'")
    end = source.index("asm=OUT/'original-bindings.S'")
    tail = source[start:end].replace('NativeHidInput', 'FairladyTouch').replace('14FairladyTouch', '13FairladyTouch')
    exec(compile(tail, str(PATCHES / 'build.py'), 'exec'), namespace)
    report = dict(original_slots=207, original_instance_bytes=208, owned_slots=namespace['owned'],
                  original_hid_text_sha256=namespace['plan']['original_executable_sha256']['com.apple.iokit.IOHIDFamily'],
                  exact_compiled_vtable_verified=True, hardware_tested=False)
    (ANALYSIS / 'touch-hid-abi.json').write_text(json.dumps(report, indent=2) + '\n')


def main():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite a Run160 release')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    runpy.run_path(str(PATCHES / 'hfi-profile.py'))['main']()
    shutil.copytree(PREVIOUS.parents[1] / 'analysis/upstream', ANALYSIS / 'upstream',
                    dirs_exist_ok=True, ignore=shutil.ignore_patterns('__pycache__'))
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    base = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))
    command = base['command']
    command.__globals__['ANALYSIS'] = ANALYSIS
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    for folder in ('boot-progress', 'adt', 'owner-policy', 'data', 'initial-var'):
        shutil.copytree(PREVIOUS / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a'))
    for folder in ('kernel', 'touch/upstream', 'gpu/fairlady'):
        (OUTPUT / folder).mkdir(parents=True, exist_ok=True)
    for folder, patch in (('boot-progress', 'boot-progress.patch'), ('boot-progress', 'gpu-checkpoint.patch')):
        command(folder + '-patch', ['git', 'apply', '--directory=' + str((OUTPUT / folder).relative_to(DEVICE)), str(PATCHES / patch)])
    for name in ('FairladyTouch.cpp', 'TouchStart.cpp', 'TouchPlatform.h'):
        shutil.copy2(PATCHES / name, OUTPUT / 'touch' / name)
    for path in (PATCHES / 'upstream').iterdir():
        if path.is_file(): shutil.copy2(path, OUTPUT / 'touch/upstream' / path.name)
    for name in ('SpmiV8.h', 'OriginalHidDeviceABI.h'):
        shutil.copy2(PREVIOUS / 'touch' / name, OUTPUT / 'touch' / name)
    for name in ('NativeAdrenoChip.h', 'NativeAdrenoRing.h', 'NativeAdrenoRing.cpp',
                 'NativeAdrenoCpInit.h', 'NativeAdrenoCpInit.cpp', 'NativeAdrenoIrq.h',
                 'NativeAdrenoIrq.cpp', 'NativeAdrenoTimer.h', 'NativeAdrenoTimer.cpp'):
        shutil.copy2(ADRENO / name, OUTPUT / 'gpu' / name)
    for name in ('FairladyGpuPreflight.h', 'FairladyGpuPreflight.cpp'):
        shutil.copy2(ADRENO / 'fairlady' / name, OUTPUT / 'gpu/fairlady' / name)
    for name in ('AdrenoPM4.c', 'AdrenoPM4.h'):
        shutil.copy2(ADRENO / 'kits/AdrenoPM4' / name, OUTPUT / 'gpu' / name)
    shutil.copy2(PATCHES / 'GpuStart.cpp', OUTPUT / 'gpu' / 'GpuStart.cpp')
    for name in ('GpuProbe.cpp', 'GpuProbe.h', 'GpuPower.cpp', 'GpuPower.h', 'GpuPowerSeq.h',
                 'GmuLoad.cpp', 'GmuLoad.h', 'GmuLoadSeq.h', 'GmuMemory.cpp', 'GmuMemory.h',
                 'GmuMemoryPlan.h', 'GmuMemoryTestSeq.h', 'QcomQtb500.h', 'GmuHfiPrepare.h', 'GmuHostMemory.h', 'GmuMemoryAccess.h',
                 'GmuCx.cpp', 'GmuCx.h', 'GmuCxSeq.h', 'GmuRails.cpp', 'GmuRails.h', 'GmuRailsSeq.h', 'GmuBusSeq.h', 'RpmhGuard.h', 'GmuClock.cpp', 'GmuClock.h', 'GmuClockSeq.h', 'GmuBoot.cpp', 'GmuBoot.h', 'GmuBootSeq.h', 'GmuHfiTables.h', 'GmuHfiAck.h', 'GmuHfiFault.h', 'GmuContext.h', 'GmuServices.h', 'GpuExecSeq.h', 'GpuZapPlan.h', 'GpuZap.cpp', 'GpuCheckpoint.h', 'GpuAperture.h', 'GpuApRing.h', 'GpuSqeObserve.h'):
        shutil.copy2(PATCHES / name, OUTPUT / 'gpu' / name)
    shutil.copytree(PATCHES / 'arm-smmu', OUTPUT / 'gpu/arm-smmu', dirs_exist_ok=True)
    runpy.run_path(str(PATCHES / 'gpu-register-profile.py'))['main'](output=OUTPUT / 'gpu/GpuRegisterProfile.h')
    firmware = runpy.run_path(str(PATCHES / 'gpu-firmware.py'))
    firmware_report = firmware['main'](output=OUTPUT / 'gpu/FirmwareBlobs.cpp',
                                       report_path=ANALYSIS / 'gpu-firmware.json')
    objects = SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    recipes = (
        ('console', OUTPUT / 'boot-progress/BootProgress.c', DEVICE / 'out/current/run107/analysis/console-compile-command.json', '-xc', 'osfmk'),
        ('touch', OUTPUT / 'touch/FairladyTouch.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('touch-start', OUTPUT / 'touch/TouchStart.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('geni-spi', OUTPUT / 'touch/upstream/GeniSpi.c', DEVICE / 'out/current/run107/analysis/probe-compile-command.json', '-xc', 'osfmk'),
        ('s3910', OUTPUT / 'touch/upstream/S3910.c', DEVICE / 'out/current/run107/analysis/probe-compile-command.json', '-xc', 'osfmk'),
        ('gpu-preflight', OUTPUT / 'gpu/fairlady/FairladyGpuPreflight.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-ring', OUTPUT / 'gpu/NativeAdrenoRing.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-cpinit', OUTPUT / 'gpu/NativeAdrenoCpInit.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-irq', OUTPUT / 'gpu/NativeAdrenoIrq.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-timer', OUTPUT / 'gpu/NativeAdrenoTimer.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-start', OUTPUT / 'gpu/GpuStart.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-probe', OUTPUT / 'gpu/GpuProbe.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-power', OUTPUT / 'gpu/GpuPower.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-load', OUTPUT / 'gpu/GmuLoad.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-memory', OUTPUT / 'gpu/GmuMemory.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-cx', OUTPUT / 'gpu/GmuCx.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gpu-zap', OUTPUT / 'gpu/GpuZap.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-boot', OUTPUT / 'gpu/GmuBoot.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-clock', OUTPUT / 'gpu/GmuClock.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-rails', OUTPUT / 'gpu/GmuRails.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('gmu-tables', OUTPUT / 'gpu/arm-smmu/ArmSmmu4K.c', DEVICE / 'out/current/run107/analysis/probe-compile-command.json', '-xc', 'osfmk'),
        ('gmu-context', OUTPUT / 'gpu/arm-smmu/ArmSmmu4KContext.c', DEVICE / 'out/current/run107/analysis/probe-compile-command.json', '-xc', 'osfmk'),
        ('gpu-firmware', OUTPUT / 'gpu/FirmwareBlobs.cpp', SDK / 'build/watchdog-compat/compile-command.json', '-xc++', 'iokit'),
        ('adreno-pm4', OUTPUT / 'gpu/AdrenoPM4.c', DEVICE / 'out/current/run107/analysis/probe-compile-command.json', '-xc', 'osfmk'))
    for name, source, recipe, language, subsystem in recipes:
        arguments = load_json(recipe)
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(source.with_suffix('.o'))
        arguments += ['-I' + str(OUTPUT / 'touch'), '-I' + str(OUTPUT / 'gpu')]
        if name == 'console':
            arguments.insert(arguments.index('-o'), '-DXNU_FAIRLADY_GPU_PROBE=1')
        command(name + '-compile', arguments, objects / subsystem / 'DEVELOPMENT')
    qualify()
    late = OUTPUT / 'touch/FairladyTouch.late.o'
    command('touch-late', ['llvm-objcopy', '--remove-section=__DATA,__mod_init_func',
        '--globalize-symbol=__GLOBAL__sub_I_FairladyTouch.cpp', str(OUTPUT / 'touch/FairladyTouch.o'), str(late)])
    touch = OUTPUT / 'touch/libFairladyTouch.a'
    command('touch-archive', ['xcrun', 'ar', 'rcs', str(touch), str(late), str(OUTPUT / 'touch/TouchStart.o'),
                             str(OUTPUT / 'touch/upstream/GeniSpi.o'), str(OUTPUT / 'touch/upstream/S3910.o')])
    gpu = OUTPUT / 'gpu/libFairladyGpu.a'
    command('gpu-archive', ['xcrun', 'ar', 'rcs', str(gpu), str(OUTPUT / 'gpu/GpuStart.o'),
        str(OUTPUT / 'gpu/GpuProbe.o'), str(OUTPUT / 'gpu/GpuPower.o'), str(OUTPUT / 'gpu/GmuLoad.o'),
        str(OUTPUT / 'gpu/GmuMemory.o'), str(OUTPUT / 'gpu/arm-smmu/ArmSmmu4K.o'),
        str(OUTPUT / 'gpu/GmuCx.o'),
        str(OUTPUT / 'gpu/GmuRails.o'), str(OUTPUT / 'gpu/GmuClock.o'), str(OUTPUT / 'gpu/GmuBoot.o'), str(OUTPUT / 'gpu/GpuZap.o'),
        str(OUTPUT / 'gpu/arm-smmu/ArmSmmu4KContext.o'),
        str(OUTPUT / 'gpu/FirmwareBlobs.o'),
        str(OUTPUT / 'gpu/fairlady/FairladyGpuPreflight.o'), str(OUTPUT / 'gpu/NativeAdrenoRing.o'),
        str(OUTPUT / 'gpu/NativeAdrenoCpInit.o'), str(OUTPUT / 'gpu/NativeAdrenoIrq.o'),
        str(OUTPUT / 'gpu/NativeAdrenoTimer.o'), str(OUTPUT / 'gpu/AdrenoPM4.o')])
    console = OUTPUT / 'boot-progress/libBootProgress.a'
    command('console-archive', ['xcrun', 'ar', 'rcs', str(console), str(OUTPUT / 'boot-progress/BootProgress.o'),
        str(DEVICE / 'out/build-support/run92/seeds/Entry.o'),
        str(DEVICE / 'out/current/run94/build/fairlady/display/LsdStorageProbe.o')])
    native = OUTPUT / 'native-ufs'
    (native / 'source').mkdir(parents=True, exist_ok=True)
    for path in sorted((DEVICE.parent / 'NativeUfs-fairlady').iterdir()):
        if path.is_file() and path.suffix in ('.c', '.cpp', '.h'):
            shutil.copy2(path, native / 'source' / path.name)
    ufs = load_json(DEVICE / 'out/current/run92/analysis/ufs-compile-command.json')
    def relocate(argument):
        argument = argument.replace(str(DEVICE / 'out/run69-build/fairlady/tree'), str(SDK))
        argument = argument.replace(str(DEVICE / 'out/current/run92/build/fairlady/ufs-source'), str(native / 'source'))
        return argument.replace(str(DEVICE / 'out/current/run92/build/fairlady/native-ufs'), str(native))
    ufs = [relocate(argument) for argument in ufs]
    command('ufs-compile', ufs, SDK / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT')
    command('ufs-archive', ['xcrun', 'ar', 'rcs', str(native / 'libNativeUfs.a'), str(native / 'NativeUfs.o'),
        str(SDK / 'build/native-ufs/original-storage-bindings.o')])
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_bytes((PREVIOUS / 'kernel/link.filelist').read_bytes())
    arguments = load_json(PREVIOUS.parents[1] / 'analysis/kernel-link-command.json')
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    before = '-Wl,-force_load,' + str(PREVIOUS / 'boot-progress/libBootProgress.a')
    assert arguments.count(before) == 1
    arguments[arguments.index(before)] = '-Wl,-force_load,' + str(console)
    old_touch = '-Wl,-force_load,' + str(PREVIOUS / 'touch/libFairladyTouch.a')
    assert arguments.count(old_touch) == 1
    arguments[arguments.index(old_touch)] = '-Wl,-force_load,' + str(touch)
    old_ufs = '-Wl,-force_load,' + str(DEVICE / 'out/current/run92/build/fairlady/native-ufs/libNativeUfs.a')
    assert arguments.count(old_ufs) == 1
    arguments[arguments.index(old_ufs)] = '-Wl,-force_load,' + str(native / 'libNativeUfs.a')
    arguments[:] = [value for value in arguments if 'libFairladyGpu.a' not in value]
    arguments.append('-Wl,-force_load,' + str(gpu))
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in (console, touch): reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute(): reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, objects)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = [path for path in OUTPUT.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py', '.S')]
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
        changed_objects=['BootProgress.o', 'FairladyTouch.o', 'TouchStart.o', 'GeniSpi.o', 'S3910.o', 'GpuStart.o', 'FirmwareBlobs.o',
                         'FairladyGpuPreflight.o', 'NativeAdrenoRing.o', 'NativeAdrenoCpInit.o', 'NativeAdrenoIrq.o',
                         'NativeAdrenoTimer.o', 'AdrenoPM4.o', 'GpuProbe.o', 'GpuPower.o', 'GmuLoad.o',
                         'GmuMemory.o', 'GmuCx.o', 'GmuRails.o', 'GmuClock.o', 'GmuBoot.o', 'GpuZap.o', 'ArmSmmu4K.o', 'ArmSmmu4KContext.o', 'NativeUfs.o'],
        touchscreen_start_enabled=True, gpu_preflight_enabled=True, gpu_acceleration_enabled=False, gpu_model='Adreno840v2',
        gpu_pre_sqe_gbif_halts_cleared=True,
        gpu_sqe_enable_at_first_published_wptr=False, gpu_sqe_empty_ring_observation_only=False,
        gpu_sqe_pre_write_control_only=False, gpu_sqe_halt_control_only=True,
        gpu_sqe_requested_control=2, gpu_sqe_bit0_requested=False, gpu_sqe_halt_readback_required=False,
        gpu_sqe_zero_readback_unconfirmed_hold=True, gpu_sqe_nonresetting_fault_snapshot=True,
        gpu_sqe_observation_ms=1000, gpu_nonzero_wptr_allowed=False, gpu_no_gx_read_until_first_cp_fence=True,
        gpu_irq_delivery_enabled=False, gpu_gmem_protect_after_authenticated_unsecure=True, gpu_protection_slots_initialized=64,
        gpu_required_context_bank=0, gpu_live_sid0_takeover_allowed=False,
        gpu_boot_iovas_independent_of_gmu_pool_offsets=True,
        gpu_boot_iovas=[0x100000, 0x180000, 0x301000, 0x302000, 0x200000, 0x300000],
        gpu_input_bits_from_idr2_ubs=True, gpu_gmu_input_bits=32,
        gpu_hupcf_enabled=True, gpu_stall_on_fault=False, gpu_context_fault_irq_enabled=False,
        gpu_ap_initial_cursors_must_be_zero=True, gpu_ap_register_image_verified=True,
        native_ufs_rebuilt=True, ufs_first_error_preserved=True, gpucc_read_only_probe=True, gpu_cx_power_sequence=True, gpu_firmware_uploaded=True,
        gpu_gmu_tcm_loaded=True, gpu_gmu_ddr_blocks_deferred=False, gpu_gmu_start_enabled=True,
        gpu_gmu_ddr_prealloc_regions=7, gpu_gmu_ddr_regions=19, gpu_gmu_ddr_pages=4263, gpu_gmu_ddr_copy_bytes=113288,
        gpu_gmu_atos_test_enabled=True, gpu_gmu_sid5_attached=True,
        gpu_gmu_sid5_temporary_route=False, gpu_gmu_atos_method='qcom-qtb500-ecats',
        gpu_hfi_prepared=True, gpu_hfi_controller_start_enabled=True, gpu_hfi_roundtrip_enabled=True,
        gpu_hfi_full_start_enabled=True, gpu_aqe_feature_enabled=False, gpu_aqe_feature_explicitly_configured=False, gpu_hfi_feature_values=[], gpu_aqe_ucode_registers=[0x818, 0x819], gpu_hfi_perf_bw_tables_enabled=True,
        gpu_host_arena_uncached=True, gpu_host_payload_volatile32=True,
        gpu_host_payload_bulk_operations=False, gpu_vrb_bytes=4096, gpu_trace_bytes=16384,
        gpu_ao_host_mask_write=0xffffffff, gpu_ao_host_mask_verify_bits=0x7f,
        gpu_clocks_before_secure_cx_and_firmware=True, gpu_tcm_payload_readback_all_words=True,
        gpu_failure_capture_before_reset=True, gpu_failure_capture_smmu_read_only=True,
        gpu_gmu_regions_privileged=False, gpu_gmu_firmware_regions_privileged=True, gpu_gmu_data_regions_noexecute=True,
        gpu_gmu_stream_privilege_override=False, gpu_gmu_smmu_bypass=False,
        gpu_gmu_instruction_ecats_enabled=True, gpu_gmu_instruction_pages=138,
        gpu_ap_ddr_bandwidth_floor_voted=True, gpu_ap_bus_vote_before_cm3=True,
        gpu_ap_bus_retained=True, gpu_ap_bus_ddr_level=11, gpu_ap_bus_average_bandwidth=0,
        gpu_hfi_query_id=None, gpu_hfi_query_type=None, gpu_hfi_table_ids=[15, 3], gpu_hfi_expected_acks=4, gpu_hfi_core_fw_start_enabled=True, gpu_hfi_start_enabled=True,
        gpu_gmu_dynamic_heaps_premapped=True, gpu_service_heap_bytes=16777216,
        gpu_shared_gpu_tables_inactive=False, gpu_active_mmu_enabled=True,
        gpu_gx_status_word=0x1f7e8, gpu_gx_power_clock_off_mask=3,
        gpu_gx_reset_register_not_used_as_power=True, gpu_full_gx_write_window_words=0xdc00,
        gpu_oob_and_gx_timeout_ms=100, gpu_ahb_timeout_control=0x1b11, gpu_ahb_timeout_registers=5,
        gpu_gx_access_requires_oob_lease=True, gpu_failure_gx_reads_require_live_lease=True,
        gpu_live_checkpoint_row_only=True, gpu_checkpoint_differing_glyphs_only=True,
        gpu_ucode_privileged_only=False, gpu_ucode_readonly_executable=True,
        gpu_unprivileged_ucode_instruction_ecats=True, gpu_raw_busy_poll_ao_only=True,
        gpu_raw_pending_failure_skips_gx=True,
        gpu_cp_smmu_aperture_required=True, gpu_cp_smmu_aperture_function=0x42000c1b,
        gpu_cp_smmu_aperture_before_vote_oob_cp=True, gpu_raw_publication_checkpoints=True,
        gpu_owned_raw_cp_smoke_enabled=False, gpu_ap_ring_smoke_enabled=False, gpu_ap_ring_bytes=8192, gpu_ap_hwsched_enabled=False, gpu_renderer_user_abi_enabled=False,
        gpu_sqe_aqe_loaded_to_owned_gpu_backing=True, gpu_zap_pas_authentication_enabled=True,
        gpu_runtime_poll_ms=10, gpu_counter_allocation_supported=False, gpu_secure_allocation_supported=False,
        gpu_hfi_start_commands=[15, 3, 14, 10], gpu_hfi_features=[], gpu_hfi_priorities=[0, 0, 0], gpu_vrb_context_from_sqe=True, gpu_hfi_queues=3, gpu_hfi_bytes=16384, gpu_log_bytes=65536,
        gpu_secure_cx_init_request=9, gpu_cx_timer_seed_enabled=True, gpu_clock_rate_programmed=True,
        gpu_clock_nominal_hz=[475000000, 150000000], gpu_clock_frequency_measured=False,
        gpu_pll_cold_lval_verify_mask=0x00ffffff, gpu_pll_alpha_verify_mask=0xffff,
        gpu_pll_opaque_config_exact_readback_required=False, gpu_pll_unused_process_byte_required=False,
        gpu_shared_gpll0_retuned=False, gpu_shared_gpll0_vote_changed=True, gpu_shared_gpll0_vote_enabled=True,
        gpu_shared_gpll0_vote_register=0x52020, gpu_shared_gpll0_vote_bit=0, gpu_export_vote_bit=16,
        gpu_counter_instruction_separator='newline', touch_identity_paired_stable_reads=2,
        gpu_cx_timer_live_offsets=[0x47100, 0x47104], gpu_cx_timer_seed_offsets=[0x67200, 0x67204],
        gpu_arc_rail_vote_enabled=True, gpu_arc_boot_floor=0x180, rpmh_touch_gpu_serialized=True,
        gpu_arc_tcs_completion_irq_enabled=True, gpu_arc_gic_spi37_must_remain_disabled=True, gpu_arc_gic_read_only=True,
        touch_legacy_gpio_subtypes=[1, 9],
        gpu_gmu_bank_selection='unrouted-and-sctlr-m-clear', gpu_gmu_context_clear_before_programming=True,
        gpu_gmu_qtb500_pa_decode='field-get-bits63:12',
        gpu_firmware_embedded_assets=firmware_report['embedded_assets'],
        gpu_mmio_accesses='GPUCC/GCC clock config, GPU CX GBIF/GMU coldboot/HFI queues, GMU TCM/reset/CX timer, GPU SMMU/QTB500/SID5/HFI, command DB, AP RSC and read-only GICD', gpu_mmio_writes=True,
        gpu_mmio_write_scope='GPUCC/GMU coldboot/cache/IRQ masks/CX timer, GPU CX GBIF, GPU SMMU/QTB500/SID5/HFI queues/VRB/trace AP RSC active CX/MX votes and GCC GPU divided-export bit16 plus AP GPLL0 vote bit0',
        gpu_engine_register_window_touched=True, gpu_cx_gbif_only=False, gpu_gx_engine_commands_enabled=True, gpu_gmu_window_touched=True, gpu_power_enabled=True,
        gpu_firmware_embedded=firmware_report['embedded_assets'],
        gpu_firmware_source=firmware_report['source'],
        old_sampling_workers_disabled=True, initial_var_entries=208, hud_rows=6,
        keys_archive_unchanged=True, display_archive_unchanged=True, keystore_archive_unchanged=True,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sources}, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    pack()


def pack():
    if BOOT.exists(): raise ValueError('Refuse to overwrite a Run160 release')
    report = load_json(ANALYSIS / 'source-build.json')
    assert digest(OUTPUT / 'kernel/kernel.macho') == report['source_kernel_sha256']
    for name, expected in report['source_sha256'].items(): assert digest(DEVICE / name) == expected, name
    for name, expected in load_json(ANALYSIS / 'reused-link-inputs.json').items(): assert digest(Path(name)) == expected, name
    os.environ.update(load_json(DEVICE / 'out/build-support/run92/environment.json'))
    packer = OUTPUT / 'adt/build-image.py'
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run160_pack'}
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    identity = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))['IDENTITY']
    namespace['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
        prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
        owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=identity)
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')


if __name__ == '__main__':
    main()
