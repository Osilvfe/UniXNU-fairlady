import hashlib
import json
import os
from pathlib import Path
import runpy
import struct
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run160'
PREVIOUS = DEVICE / 'out/current/run113'
OUTPUT = CURRENT / 'build/fairlady'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run160/UniXNU-fairlady-run160-sqe-readback-boot.img'
ADRENO = DEVICE.parent / 'NativeAdreno-fairlady'


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    runpy.run_path(str(Path(__file__).with_name('sqe-test.py')))['audit']()
    runpy.run_path(str(Path(__file__).with_name('bus-test.py')))['audit']()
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
    old_raw, _, old_combined, _ = unpack(DEVICE / 'artifacts/current/run114/UniXNU-fairlady-run114-gpucc-probe-boot.img')
    assert digest(old_raw) == 'd0e2d38f4255faff5fb6adebf4cd1b011e3d70287823611e60f3418e3b3a34c6'
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run160-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'; previous.write_bytes(old_combined[prefix:])
        current = Path(temporary) / 'current.fat'; current.write_bytes(combined[prefix:])
        assert current.stat().st_size == previous.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
        expected = pack['read_fat_file'](previous, pack['CONFIG_PATH'])
        assert pack['read_fat_file'](current, pack['CONFIG_PATH']) == expected
    before = json.loads((PREVIOUS / 'prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'codeless_components', 'original_executable_sha256', 'early_security_initializers',
                 'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert before[name] == after[name], name
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN160 / 21H461' in kernel and b'RUN113 / 21H461' not in kernel
    assert b'GMUM E=%u n=%u pg=%u cb=%u hw=%u/%u sid=5 on=%u' in kernel
    assert b'GMUH q=3 tbl=%x log=%x cfg=%u reset=%u' in kernel
    assert b'GMUCX s=%u/%d q=%llx/%llx r=%llx/%llx t=%u hz=%llu clk=%x/%x reset=%u' in kernel
    assert b'GMUCX FAIL s=%u/%d q=%llx/%llx r=%llx/%llx calls=%u irq=%u reset=%u' in kernel
    assert (OUTPUT / 'gpu/GmuHfiPrepare.h').read_bytes() == Path(__file__).with_name('GmuHfiPrepare.h').read_bytes()
    assert b'GMUM CB s=%u/%u sc=%x scan=%u/%u/%u ctl=%x' in kernel
    assert b'GMUM PA s=%u/%u cb=%x hw=%u/%u va=%llx raw=%llx got=%llx want=%llx off=%u' in kernel
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected in source['source_sha256'].items(): assert digest((DEVICE / name).read_bytes()) == expected, name
    for name in ('FairladyTouch.cpp', 'TouchStart.cpp', 'TouchPlatform.h'):
        assert (OUTPUT / 'touch' / name).read_bytes() == Path(__file__).with_name(name).read_bytes(), name
        prior = (DEVICE / 'patches/run127' / name).read_text()
        if name == 'FairladyTouch.cpp':
            prior = prior.replace('#include "TouchPlatform.h"', '#include "TouchPlatform.h"\n#include "RpmhGuard.h"', 1)
            prior = prior.replace('        phase("VDDI");', '        FairladyRpmhGuard guard;\n        if (!guard) { phase("RPMH-lock"); return -16; }\n        phase("VDDI");', 1)
        assert Path(__file__).with_name(name).read_text() == prior, name
        assert Path(__file__).with_name(name).read_bytes() == (DEVICE / 'patches/run128' / name).read_bytes(), name
    for name in ('GeniSpi.c', 'GeniSpi.h', 'S3910.c', 'S3910.h', 'Reports.h', 'SmmuTakeover.h'):
        assert (OUTPUT / 'touch/upstream' / name).read_bytes() == (Path(__file__).with_name('upstream') / name).read_bytes(), name
    for name in ('NativeAdrenoChip.h', 'NativeAdrenoRing.h', 'NativeAdrenoRing.cpp', 'NativeAdrenoCpInit.h',
                 'NativeAdrenoCpInit.cpp', 'NativeAdrenoIrq.h', 'NativeAdrenoIrq.cpp',
                 'NativeAdrenoTimer.h', 'NativeAdrenoTimer.cpp'):
        assert (OUTPUT / 'gpu' / name).read_bytes() == (ADRENO / name).read_bytes(), name
    for name in ('FairladyGpuPreflight.h', 'FairladyGpuPreflight.cpp'):
        assert (OUTPUT / 'gpu/fairlady' / name).read_bytes() == (ADRENO / 'fairlady' / name).read_bytes(), name
    for name in ('AdrenoPM4.c', 'AdrenoPM4.h'):
        assert (OUTPUT / 'gpu' / name).read_bytes() == (ADRENO / 'kits/AdrenoPM4' / name).read_bytes(), name
    assert (OUTPUT / 'gpu/GpuStart.cpp').read_bytes() == Path(__file__).with_name('GpuStart.cpp').read_bytes()
    for name in ('GpuProbe.cpp', 'GpuProbe.h', 'GpuPower.cpp', 'GpuPower.h', 'GpuPowerSeq.h',
                 'GmuLoad.cpp', 'GmuLoad.h', 'GmuLoadSeq.h', 'GmuMemory.cpp', 'GmuMemory.h',
                 'GmuMemoryPlan.h', 'GmuMemoryTestSeq.h', 'GmuHostMemory.h', 'GmuMemoryAccess.h', 'QcomQtb500.h', 'GmuCx.cpp', 'GmuCx.h', 'GmuCxSeq.h',
                 'GmuRails.cpp', 'GmuRails.h', 'GmuRailsSeq.h', 'RpmhGuard.h', 'GmuClock.cpp', 'GmuClock.h', 'GmuClockSeq.h', 'GmuBoot.cpp', 'GmuBoot.h', 'GmuBootSeq.h', 'GmuHfiTables.h', 'GmuHfiAck.h', 'GmuHfiFault.h', 'GmuContext.h', 'GmuServices.h', 'GpuExecSeq.h', 'GpuZapPlan.h', 'GpuZap.cpp', 'GpuCheckpoint.h', 'GpuAperture.h', 'GpuApRing.h'):
        assert (OUTPUT / 'gpu' / name).read_bytes() == Path(__file__).with_name(name).read_bytes(), name
    for path in Path(__file__).with_name('arm-smmu').iterdir():
        assert (OUTPUT / 'gpu/arm-smmu' / path.name).read_bytes() == path.read_bytes(), path.name
    pinned = json.loads(Path(__file__).with_name('arm-smmu-source.json').read_text())
    for name, expected in pinned['files'].items():
        assert digest((Path(__file__).with_name('arm-smmu') / name).read_bytes()) == expected
    nativeufs = DEVICE.parent / 'NativeUfs-fairlady'
    for path in (OUTPUT / 'native-ufs/source').iterdir():
        if path.is_file() and path.suffix in ('.c', '.cpp', '.h'):
            assert path.read_bytes() == (nativeufs / path.name).read_bytes(), path.name
    firmware = runpy.run_path(str(Path(__file__).with_name('gpu-firmware.py')))
    firmware_report, firmware_assets = firmware['inspect'](DEVICE / 'out/inputs/gpu-firmware/21H461')
    assert firmware_report['provided'] and len(firmware_assets) == 4
    build_report = json.loads((ANALYSIS / 'source-build.json').read_text())
    ap_report = json.loads((ANALYSIS / 'ap-ring-tests.json').read_text())
    assert ap_report['asan_ubsan_passed'] and ap_report['actual_native_ring_and_production_doorbell_exercised']
    assert ap_report['ap_four_ack_all256_offsets_exercised']
    assert not build_report['gpu_ap_ring_smoke_enabled'] and not build_report['gpu_ap_hwsched_enabled']
    assert build_report['gpu_sqe_halt_control_only'] and not build_report['gpu_nonzero_wptr_allowed']
    assert not build_report['gpu_sqe_pre_write_control_only'] and build_report['gpu_sqe_requested_control'] == 2
    assert not build_report['gpu_sqe_bit0_requested'] and not build_report['gpu_sqe_halt_readback_required']
    assert build_report['gpu_sqe_zero_readback_unconfirmed_hold'] and build_report['gpu_sqe_nonresetting_fault_snapshot']
    assert build_report['gpu_sqe_observation_ms'] == 1000
    assert not build_report['gpu_owned_raw_cp_smoke_enabled']
    assert build_report['gpu_pre_sqe_gbif_halts_cleared'] and build_report['gpu_protection_slots_initialized'] == 64
    assert build_report['gpu_required_context_bank'] == 0 and not build_report['gpu_live_sid0_takeover_allowed']
    assert build_report['gpu_ap_initial_cursors_must_be_zero'] and build_report['gpu_ap_register_image_verified']
    assert build_report['gpu_firmware_embedded'] == len(firmware_assets) == 4
    with tempfile.TemporaryDirectory(prefix='run160-firmware-') as generated:
        target = Path(generated) / 'FirmwareBlobs.cpp'
        firmware['generate'](firmware_assets, target)
        assert target.read_bytes() == (OUTPUT / 'gpu/FirmwareBlobs.cpp').read_bytes()
    assert 'fairlady_gpu_firmware_count __attribute__((used)) = 4;' in (OUTPUT / 'gpu/FirmwareBlobs.cpp').read_text()
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        with Path(name).open('rb') as stream: assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    assert (OUTPUT / 'kernel/link.filelist').read_bytes() == (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_bytes()
    arguments = json.loads((ANALYSIS / 'kernel-link-command.json').read_text())
    expected_arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    expected_arguments[expected_arguments.index('-filelist') + 1] = str(OUTPUT / 'kernel/link.filelist')
    expected_arguments[expected_arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    old_console = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady/boot-progress/libBootProgress.a')
    expected_arguments[expected_arguments.index(old_console)] = '-Wl,-force_load,' + str(OUTPUT / 'boot-progress/libBootProgress.a')
    old_touch = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady/touch/libFairladyTouch.a')
    expected_arguments[expected_arguments.index(old_touch)] = '-Wl,-force_load,' + str(OUTPUT / 'touch/libFairladyTouch.a')
    expected_arguments[:] = [value for value in expected_arguments if 'libFairladyGpu.a' not in value]
    expected_arguments.append('-Wl,-force_load,' + str(OUTPUT / 'gpu/libFairladyGpu.a'))
    old_ufs = '-Wl,-force_load,' + str(DEVICE / 'out/current/run92/build/fairlady/native-ufs/libNativeUfs.a')
    assert expected_arguments.count(old_ufs) == 1
    expected_arguments[expected_arguments.index(old_ufs)] = '-Wl,-force_load,' + str(OUTPUT / 'native-ufs/libNativeUfs.a')
    assert arguments == expected_arguments
    inherited = DEVICE / 'out/current/run109/build/fairlady'
    for filename, base_folder, folder in (
            ('boot-progress.patch', PREVIOUS / 'build/fairlady', 'boot-progress'),
            ('protocol.patch', inherited, 'touch/upstream'),
            ('protocol-header.patch', inherited, 'touch/upstream')):
        patch = Path(__file__).with_name(filename)
        for base, reverse in ((base_folder / folder, []), (OUTPUT / folder, ['--reverse'])):
            subprocess.run(['git', 'apply', '--check', *reverse, '--directory=' + str(base.relative_to(DEVICE)), str(patch)], cwd=DEVICE, check=True)
    abi = runpy.run_path(str(DEVICE / 'patches/run107/hid-abi.py'))
    _, qualified = abi['prepare'](reference=CURRENT / 'prelink/kernel.prelinked.macho', output=ANALYSIS / 'final-hid-abi')
    assert (ANALYSIS / 'final-hid-abi/OriginalHidDeviceABI.h').read_bytes() == (OUTPUT / 'touch/OriginalHidDeviceABI.h').read_bytes()
    layout = runpy.run_path(str(DEVICE / 'drivers/BootProgress/Test/early-alignment.py'))
    native = (OUTPUT / 'kernel/kernel.macho').read_bytes()
    _, symbols = layout['macho'](native)
    native_image = qualified['macho'](native)

    def read(address, length):
        offset = qualified['backed_offset'](native_image['segments'], address, length, len(native))
        return native[offset:offset + length]

    table = struct.unpack('<207Q', read(symbols['__ZTV13FairladyTouch'] + 16, 207 * 8))
    owned = set(json.loads((ANALYSIS / 'touch-hid-abi.json').read_text())['owned_slots'])
    for index, address in enumerate(table):
        if index not in owned: assert address == qualified['methods'][index], (index, hex(address))
    original = (OUTPUT / 'touch/FairladyTouch.o').read_bytes()
    late = (OUTPUT / 'touch/FairladyTouch.late.o').read_bytes()
    codes = []
    for blob in (original, late):
        image = qualified['macho'](blob)
        section = next(section for segment in image['segments'] for section in segment['sections'] if section['name'] == '__text')
        codes.append(blob[section['fileoff']:section['fileoff'] + section['size']])
    assert codes[0] == codes[1]
    assert not any(section['name'] == '__mod_init_func' for segment in image['segments'] for section in segment['sections'])
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert host['gmu_vendor_privileged_ap00_and_scoped_execute_leaves_exercised']
    assert host['gmu_real_167_page_test_uses_production_permission_helper']
    assert host['gmu_138_privileged_instruction_ecats_and_failure_rollback_exercised']
    assert build_report['gpu_gmu_instruction_ecats_enabled'] and build_report['gpu_gmu_instruction_pages'] == 138
    assert not build_report['gpu_gmu_regions_privileged'] and build_report['gpu_gmu_firmware_regions_privileged'] and build_report['gpu_gmu_data_regions_noexecute']
    assert not build_report['gpu_gmu_stream_privilege_override'] and not build_report['gpu_gmu_smmu_bypass']
    for name in ('vendor_clock_before_cx_security_timer_and_firmware_order_verified',
                 'all_143_tcm_payload_words_and_interior_corruption_exercised',
                 'failure_snapshot_before_reset_and_smmu_fields_preserved', 'compact_failure_mark_fault_hud_exercised'):
        assert host[name]
    for name in ('gpu_clocks_before_secure_cx_and_firmware', 'gpu_tcm_payload_readback_all_words',
                 'gpu_failure_capture_before_reset', 'gpu_failure_capture_smmu_read_only'):
        assert build_report[name]
    assert b'GMUB s=%u/%d fw=%x b=%x fs=%x/%x va=%llx sy=%x ao=%x rst=%u' in kernel
    bootstrap = json.loads((ANALYSIS / 'firmware-bootstrap.json').read_text())
    assert bootstrap['mark_gmu_address'] == 0x10007fdc and bootstrap['mark_host_word'] == 0x1d3f7
    assert host['run134_exact_ao7f_readback_false_rejection_reproduced']
    assert host['ao_mask_all_seven_bits_required_and_reserved_bits_ignored']
    assert host['ao_mask_unreadable_or_ignored_write_refused_before_release']
    assert build_report['gpu_ao_host_mask_write'] == 0xffffffff
    assert build_report['gpu_ao_host_mask_verify_bits'] == 0x7f
    assert host['nc_actual_allocator_cached_and_uncached_paths_exercised']
    assert host['nc_volatile32_copy_zero_readback_and_alignment_exercised']
    assert host['nc_target_macho_and_actual_memory_ir_exercised']
    nc = json.loads((ANALYSIS / 'nc-memory-assembly.json').read_text())
    assert not nc['preflight'] and nc['run133_exact_abort_instruction_confirmed']
    assert nc['fixture_volatile_access_widths'] == ['32']
    assert not nc['nc_helpers_generic_bulk_calls'] and not nc['nc_helpers_dc_zva']
    assert not nc['nc_helpers_simd_registers']
    assert nc['actual_memory_object_sha256'] == digest((OUTPUT / 'gpu/GmuMemory.o').read_bytes())
    assert build_report['gpu_host_payload_volatile32'] and not build_report['gpu_host_payload_bulk_operations']
    assert all(value for key, value in host.items() if key != 'hardware_tested')
    assert host['actual_read_adapter_exercised'] and host['smmu_geometry_conflicts_and_owned_high_dma_exercised']
    assert host['exact_v1_negotiated_trailer_lengths'] and host['old_fixed_length_overread_reproduced']
    assert host['empty_failure_report_not_injected'] and host['panic_caller_and_raw_format_visible_before_formatter']
    assert host['actual_timer_recovers_after_500_errors'] and host['backoff_capped_at_250_ms']
    assert host['first_springboard_exit_reason_exercised']
    assert host['gpu_preflight_status_row_composed']
    assert host['gpu_preflight_asan_ubsan_passed']
    assert host['nativeufs_host_tests_passed'] and host['ufs_first_error_and_end_preserved']
    assert host['gpu_power_sequence_exercised'] and host['gmu_tcm_loader_exercised']
    assert host['gmu_ddr_plan_copy_and_atos_exercised']
    assert host['gmu_run120_nonzero_disabled_bank_rejection_reproduced']
    assert host['gmu_disabled_nonzero_sctlr_and_clear_first_exercised']
    assert host['gmu_routed_enabled_banks_preserved'] and host['gmu_no_bank_diagnostics_exercised']
    assert host['qcom_ecats_142_pages_with_nonzero_disabled_sctlr_exercised']
    assert host['qtb500_64bit_fence_input_done_and_full_pa_exercised']
    assert host['qtb500_busy_timeout_fault_restore_exercised']
    assert host['qtb500_legacy_arm_tbu_mmio_forbidden'] and host['run121_wrong_arm_tbu_layout_reproduced']
    assert host['qtb500_field_get_mask_and_shift_exercised'] and host['qtb500_encoded_hardware_example_exercised']
    assert host['run122_mask_only_rejection_reproduced']
    assert host['qtb500_decoded_and_expected_failure_fields_exercised']
    assert host['gen8_hfi_17_headers_64k_log_and_queue_geometry_exercised']
    assert host['retained_sid5_167_pages_and_route_change_rollback_exercised']
    assert host['hfi_registers_require_reset_and_verify_readback']
    assert host['standard64_gpu_scm_init9_and_x6_resume_exercised']
    assert host['cx_timer_progress_irq_restoration_and_failures_exercised']
    assert host['legacy_gpio_1_9_layout_scoped_and_readback_exercised']
    assert host['macho_counter_instructions_and_run125_regression_exercised']
    assert host['paired_pmic_identity_stability_and_invalid_types_exercised']
    assert host['arc_aux_indices_boot_floor_and_active_fresh_ack_exercised']
    assert host['arc_malformed_busy_partial_and_timeout_refusals_exercised']
    assert host['actual_rpmh_guard_bounds_and_scope_release_exercised']
    assert host['actual_arc_hud_and_six_row_layout_exercised']
    assert host['run128_masked_completion_false_timeout_reproduced']
    assert host['tcs_completion_gate_gic_refusal_and_timeout_mask_exercised']
    assert build_report['gpu_arc_tcs_completion_irq_enabled']
    assert build_report['gpu_arc_gic_spi37_must_remain_disabled'] and build_report['gpu_arc_gic_read_only']
    assert build_report['gpu_arc_rail_vote_enabled'] and build_report['gpu_arc_boot_floor'] == 0x180
    assert build_report['rpmh_touch_gpu_serialized']
    assert b'GMUV s=%u/%d cx=%x/%u mx=%x/%u v=%x/%x a=%x h=%x/%x tcs=%u rst=%u' in kernel
    assert host['run130_vote_mode_opmode_false_rejection_reproduced']
    assert host['gpll0_manual_and_vote_mode_separated']
    assert host['gpll0_owned_vote_bit_preserves_other_clients']
    assert host['gpll0_vote_lock_timeout_and_no_downvote_exercised']
    assert host['shared_parent_final_stability_exercised']
    assert build_report['gpu_shared_gpll0_vote_enabled']
    assert build_report['gpu_shared_gpll0_vote_register'] == 0x52020 and build_report['gpu_shared_gpll0_vote_bit'] == 0
    assert host['run131_exact_lval_readback_false_refusal_reproduced']
    assert host['taycan_lval_functional_masks_and_optional_high_byte_exercised']
    assert host['opaque_analog_writes_and_functional_lock_validation_exercised']
    assert host['pcal_field23_16_only_when_needed_and_corner_bound_exercised']
    assert build_report['gpu_pll_cold_lval_verify_mask'] == 0x00ffffff
    assert build_report['gpu_pll_alpha_verify_mask'] == 0xffff
    assert not build_report['gpu_pll_opaque_config_exact_readback_required']
    assert not build_report['gpu_pll_unused_process_byte_required']
    assert host['gen8_cold_registers_fresh_fw_and_hfi_ready_exercised']
    assert host['run137_get_gpuclk_no_entry_reproduced']
    for name in ('run138_generic_three_word_false_refusal_reproduced',
                 'command_specific_generic_and_value_ack_matrix_exercised',
                 'all_256_ring_positions_with_three_word_ack_exercised',
                 'unserviced_requests_duplicate_acks_and_post_ack_faults_refused'):
        assert host[name], name
    assert host['hfi_perf_bw_vendor_tables_and_runtime_database_exercised']
    assert host['hfi_two_correlated_ack_wrap_padding_and_negative_refusal_exercised']
    assert host['hfi_corrupt_indices_packets_wrong_ack_and_errors_refused']
    assert host['gmu_clock_memory_gic_guard_and_reset_isolation_exercised']
    assert host['gmu_monotonic_counter_deadlines_and_macho_instructions_exercised']
    assert host['actual_boot_hud_and_six_row_layout_exercised']
    assert host['vrb_and_drop_trace_167_page_memory_exercised']
    assert build_report['gpu_gmu_start_enabled'] and build_report['gpu_hfi_roundtrip_enabled']
    assert build_report['gpu_host_arena_uncached'] and build_report['gpu_vrb_bytes'] == 4096
    assert build_report['gpu_trace_bytes'] == 16384 and build_report['gpu_hfi_full_start_enabled']
    assert build_report['gpu_ap_ddr_bandwidth_floor_voted'] and build_report['gpu_gx_engine_commands_enabled']
    assert b'GMUB s=%u/%d fw=%x h=%x ack=%u d=%x e=%x rst=%u at=%x v=%x' in kernel
    for name in ('GmuClockSeq.h', 'GmuClock.cpp', 'GmuClock.h'):
        assert Path(__file__).with_name(name).read_bytes() == (DEVICE / 'patches/run132' / name).read_bytes()
    assert host['gen8_clock_calibration_lock_and_scoped_rcg_exercised']
    assert host['shared_gpll0_and_live_foreign_pll_preserved']
    assert host['clock_rails_reset_ownership_and_timeout_refusals_exercised']
    assert host['actual_clock_hud_and_six_row_layout_exercised']
    assert build_report['gpu_clock_nominal_hz'] == [475000000, 150000000]
    assert not build_report['gpu_shared_gpll0_retuned'] and build_report['gpu_shared_gpll0_vote_changed']
    assert not build_report['gpu_clock_frequency_measured'] and build_report['gpu_export_vote_bit'] == 16
    assert b'GMUCK s=%u/%d lock=%u gv=%u MHz=475/150 g=%x h=%x rst=%u' in kernel
    assert b'GMUCK s=%u/%d lock=%u gp=%u/%x/%x/%x/%x at=%x v=%x rst=%u' in kernel
    assert host['distinct_seed_and_live_counter_with_frozen_refusal_exercised']
    assert host['run126_static_seed_false_failure_reproduced']
    assert build_report['gpu_cx_timer_live_offsets'] == [0x47100, 0x47104]
    assert build_report['gpu_cx_timer_seed_offsets'] == [0x67200, 0x67204]
    assembly = json.loads((ANALYSIS / 'counter-assembly.json').read_text())
    assert assembly['macho_semicolon_comment_root_cause_reproduced']
    assert assembly['probe_counter_instructions'] == dict(semicolon=0, newline=1)
    assert assembly['run125_actual_counter_instructions'] == 0
    assert assembly['run160_actual_counter_instructions'] >= 4
    assert assembly['current_object_sha256'] == digest((OUTPUT / 'gpu/GmuCx.o').read_bytes())
    assert assembly['previous_object_sha256'] == digest((DEVICE / 'out/current/run125/build/fairlady/gpu/GmuCx.o').read_bytes())
    assert build_report['gpu_counter_instruction_separator'] == 'newline'
    assert build_report['touch_identity_paired_stable_reads'] == 2
    assert build_report['gpu_secure_cx_init_request'] == 9 and build_report['gpu_cx_timer_seed_enabled']
    assert build_report['gpu_clock_rate_programmed'] and build_report['touch_legacy_gpio_subtypes'] == [1, 9]
    assert build_report['gpu_gmu_ddr_prealloc_regions'] == 7 and build_report['gpu_gmu_ddr_pages'] == 4263 and build_report['gpu_gmu_ddr_regions'] == 19
    assert build_report['gpu_gmu_ddr_copy_bytes'] == 113288 and build_report['gpu_gmu_atos_test_enabled']
    assert build_report['gpu_gmu_sid5_attached']
    assert not build_report['gpu_gmu_sid5_temporary_route'] and build_report['gpu_gmu_atos_method'] == 'qcom-qtb500-ecats'
    assert build_report['gpu_gmu_bank_selection'] == 'unrouted-and-sctlr-m-clear'
    assert build_report['gpu_gmu_context_clear_before_programming']
    assert build_report['gpu_gmu_qtb500_pa_decode'] == 'field-get-bits63:12'
    assert build_report['gpu_hfi_prepared'] and build_report['gpu_hfi_controller_start_enabled']
    assert build_report['gpu_hfi_bytes'] == 16384 and build_report['gpu_log_bytes'] == 65536
    assert build_report['native_ufs_rebuilt'] and build_report['ufs_first_error_preserved']
    assert build_report['hud_rows'] == 6
    ufs_report = json.loads((ANALYSIS / 'nativeufs-host-tests/report.json').read_text())
    assert ufs_report['passed'] and all(value == dict(build_returncode=0, test_returncode=0)
                                        for value in ufs_report['results'].values())
    nativeadreno = json.loads((ANALYSIS / 'nativeadreno-host-tests/report.json').read_text())
    assert nativeadreno['passed'] and nativeadreno['results']['preflight'] == dict(build_returncode=0, test_returncode=0)
    audit = json.loads((ANALYSIS / 'hardware-audit.json').read_text())
    assert audit['touchscreen']['avdd'] == 'PMH0110_D GPIO9 SID3 peripheral0x90'
    assert audit['touchscreen']['legacy_gpio_subtypes'] == [1, 9]
    assert audit['touchscreen']['identity_paired_stable_reads'] == 2
    identity_source = json.loads(Path(__file__).with_name('identity-source.json').read_text())
    assert audit['touchscreen']['identity_upstream'] == identity_source
    assert digest((Path(__file__).parent / identity_source['file']).read_bytes()) == identity_source['sha256']
    gpu_audit = audit['gpu']
    assert not gpu_audit['gpu_ap_ring_smoke_enabled'] and not gpu_audit['gpu_ap_hwsched_enabled']
    assert gpu_audit['gpu_hfi_start_commands'] == build_report['gpu_hfi_start_commands'] == [15, 3, 14, 10]
    assert gpu_audit['gpu_hfi_expected_acks'] == build_report['gpu_hfi_expected_acks'] == 4
    assert gpu_audit['gpucc_read_only_probe'] and gpu_audit['gpu_cx_power_sequence']
    assert gpu_audit['gpu_mmio_writes'] == 'GPUCC/GMU coldboot/cache/IRQ masks/CX timer, GPU CX GBIF, GPU SMMU/QTB500/SID5/HFI queues/VRB/trace AP RSC active CX/MX votes and GCC GPU divided-export bit16 plus AP GPLL0 vote bit0'
    assert gpu_audit['gpu_mmio_writes'] == build_report['gpu_mmio_write_scope']
    assert gpu_audit['gpu_mmio_accesses'] == build_report['gpu_mmio_accesses']
    assert gpu_audit['gpu_secure_cx_init_request'] == 9 and gpu_audit['gpu_cx_timer_seed_enabled']
    assert gpu_audit['gpu_clock_rate_programmed']
    assert gpu_audit['gpu_clock_nominal_hz'] == build_report['gpu_clock_nominal_hz']
    assert not gpu_audit['gpu_shared_gpll0_retuned'] and gpu_audit['gpu_shared_gpll0_vote_changed']
    clocks = json.loads(Path(__file__).with_name('clock-source.json').read_text())
    assert gpu_audit['clocks_upstream'] == clocks and not clocks['compiled']
    for name, expected in clocks['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    assert gpu_audit['gpu_arc_rail_vote_enabled'] and gpu_audit['gpu_arc_boot_floor'] == 0x180
    assert gpu_audit['rpmh_touch_gpu_serialized']
    assert gpu_audit['gpu_arc_tcs_completion_irq_enabled']
    assert gpu_audit['gpu_arc_gic_spi37_must_remain_disabled'] and gpu_audit['gpu_arc_gic_read_only']
    arc_source = json.loads(Path(__file__).with_name('arc-source.json').read_text())
    assert gpu_audit['arc_upstream'] == arc_source and not arc_source['compiled']
    for name, expected in arc_source['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    assert gpu_audit['gpu_counter_instruction_separator'] == 'newline'
    timer_source = json.loads(Path(__file__).with_name('timer-readback-source.json').read_text())
    assert gpu_audit['timer_readback_upstream'] == timer_source and not timer_source['compiled']
    for name, expected in timer_source['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    assert gpu_audit['gpu_cx_timer_live_offsets'] == build_report['gpu_cx_timer_live_offsets']
    assert gpu_audit['gpu_cx_timer_seed_offsets'] == build_report['gpu_cx_timer_seed_offsets']
    cx_source = json.loads(Path(__file__).with_name('cx-source.json').read_text())
    assert gpu_audit['cx_upstream'] == cx_source and not cx_source['compiled']
    for name, expected in cx_source['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    assert gpu_audit['gpu_engine_register_window_touched'] and gpu_audit['gpu_gmu_window_touched']
    assert gpu_audit['gpu_firmware_uploaded'] and gpu_audit['gpu_gmu_tcm_loaded']
    assert gpu_audit['gpu_gmu_tcm_blocks'] == dict(itcm_words=127, dtcm_words=16, ddr_blocks=1, ddr_bytes=113288)
    assert not gpu_audit['gpu_gmu_ddr_blocks_deferred'] and gpu_audit['gpu_gmu_start_enabled']
    assert gpu_audit['gpu_gmu_atos_test_enabled'] and gpu_audit['gpu_gmu_sid5_attached']
    assert not gpu_audit['gpu_gmu_sid5_temporary_route'] and gpu_audit['gpu_gmu_atos_method'] == 'qcom-qtb500-ecats'
    assert gpu_audit['gpu_gmu_bank_selection'] == 'unrouted-and-sctlr-m-clear'
    assert gpu_audit['gpu_gmu_context_clear_before_programming']
    context_source = json.loads(Path(__file__).with_name('context-bank-source.json').read_text())
    assert gpu_audit['context_bank_upstream'] == context_source
    assert digest((Path(__file__).parent / context_source['file']).read_bytes()) == context_source['sha256']
    qtb_source = json.loads(Path(__file__).with_name('qtb500-source.json').read_text())
    assert gpu_audit['qtb500_upstream'] == qtb_source and not gpu_audit['legacy_arm_tbu_interface_used']
    assert gpu_audit['gpu_gmu_qtb500_pa_decode'] == 'field-get-bits63:12'
    assert qtb_source['transaction']['physical_address_shift'] == 12
    assert digest((Path(__file__).parent / qtb_source['file']).read_bytes()) == qtb_source['sha256']
    hfi_source = json.loads(Path(__file__).with_name('hfi-source.json').read_text())
    boot = json.loads(Path(__file__).with_name('boot-source.json').read_text())
    assert gpu_audit['boot_upstream'] == boot and not boot['compiled']
    for name, expected in boot['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    assert gpu_audit['hfi_upstream'] == hfi_source
    assert gpu_audit['gpu_hfi_prepared'] and gpu_audit['gpu_hfi_controller_start_enabled']
    assert gpu_audit['gpu_gmu_ddr_regions'] == 19 and gpu_audit['gpu_gmu_ddr_pages'] == 4263
    for name, expected in hfi_source['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    assert gpu_audit['gpu_power_enabled'] and gpu_audit['gpu_gmu_start_enabled']
    assert not gpu_audit['gpu_acceleration_enabled']
    for name, expected in audit['source_evidence_sha256'].items(): assert digest((DEVICE / name).read_bytes()) == expected
    gpu_reference = json.loads((ANALYSIS / 'gpu-reference-audit.json').read_text())
    assert gpu_reference['revision'] == '5bbeb3b8d049a637a595090319835a49e58a8b56'
    assert gpu_reference['a8xx_software_register_peer_tests_passed'] and gpu_reference['asan_ubsan']
    assert gpu_reference['tested_components'] == ['ring', 'cpinit', 'irq', 'timer']
    for name, expected in gpu_reference['source_sha256'].items():
        assert digest((ANALYSIS / 'upstream/nativeadreno-myron-a8xx' / name).read_bytes()) == expected, name
    for name, expected in gpu_reference['pm4_sha256'].items():
        assert digest((ANALYSIS / 'upstream/nativeadreno-myron-a8xx/AdrenoPM4' / name).read_bytes()) == expected, name
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    assert metadata['physical_store_writes_disabled'] and metadata['unchanged_firmware_chain']
    assert metadata['matched_userland_sha256'] == 'fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093'
    assert digest((DEVICE / 'artifacts/current/run124/UniXNU-fairlady-run124-gmu-hfi-prepare-boot.img').read_bytes()) == '7fb4ff7eaccce1f23c4d07fa5fcbc405ba7b26824a333f698378a2cd92b2dbbc'
    assert digest((DEVICE / 'artifacts/current/run125/UniXNU-fairlady-run125-gmu-cx-prereq-boot.img').read_bytes()) == '83469dba5a9522bef0602f915ddd8aadfb1b85e0c6aaab99bf4293a29e1bf2ba'
    assert digest((DEVICE / 'artifacts/current/run126/UniXNU-fairlady-run126-counter-identity-boot.img').read_bytes()) == 'c05142142a85fbfeb8f87cd7072064f4529dcd4842777a5828c311296ab52df3'
    assert digest((DEVICE / 'artifacts/current/run127/UniXNU-fairlady-run127-timer-readback-boot.img').read_bytes()) == 'bed0425f66b4459b5d6a295c2650f8b13f1218f506b4be0d517cf11841d6e924'
    assert digest((DEVICE / 'artifacts/current/run128/UniXNU-fairlady-run128-arc-rails-boot.img').read_bytes()) == '12228ed52a4e2564e716e452c7b804f15ec0b15a925ae587aa307b5d804376b5'
    assert digest((DEVICE / 'artifacts/current/run129/UniXNU-fairlady-run129-arc-completion-boot.img').read_bytes()) == '2f770359b3d81b77941643c33801f4a28fccbc878e255c7a63cf94a96c3fc928'
    assert digest((DEVICE / 'artifacts/current/run130/UniXNU-fairlady-run130-gmu-clocks-boot.img').read_bytes()) == 'cc57b353f543247bb7595d6645a416e865ff54a834257c8d75c028a05c0ef0f7'
    assert digest((DEVICE / 'artifacts/current/run131/UniXNU-fairlady-run131-gpll0-vote-boot.img').read_bytes()) == '85d2ec91d55d88ae6712cc6455debd393ee372b7dbefff0eab74002275c89ec6'
    assert digest((DEVICE / 'artifacts/current/run132/UniXNU-fairlady-run132-pll-readback-boot.img').read_bytes()) == 'a09971585c0de720680627357ef6687f4f3091d8f87562d0ed6f8862689bdd0e'
    assert digest((DEVICE / 'artifacts/current/run133/UniXNU-fairlady-run133-gmu-coldboot-boot.img').read_bytes()) == '769362db3157096f23808b9811ff94245afb31c5b6d3a7b30ad73c214f3e13ce'
    assert digest((DEVICE / 'artifacts/current/run134/UniXNU-fairlady-run134-nc-word-access-boot.img').read_bytes()) == '3bcb63a0721a697eb513e7ad6532f54aa8ec9f56c6c1f9baea81f1ce921c172f'
    assert digest((DEVICE / 'artifacts/current/run135/UniXNU-fairlady-run135-ao-mask-readback-boot.img').read_bytes()) == '2e7e6d669c51e49a8dd30ddc392b69f933f49261012b442a87663a285797404d'
    assert digest((DEVICE / 'artifacts/current/run136/UniXNU-fairlady-run136-gmu-vendor-order-boot.img').read_bytes()) == 'e064db48556e345d35d00757e1515c45ca00e030b40f605d0632872e7ce72dee'
    assert digest((DEVICE / 'artifacts/current/run137/UniXNU-fairlady-run137-gmu-privileged-boot.img').read_bytes()) == 'bac7e73abb1862210c23232212143ec170e0a31feccf583fe125ea2670b0ed79'
    assert build_report['gpu_hfi_perf_bw_tables_enabled'] and build_report['gpu_hfi_expected_acks'] == 4
    assert build_report['gpu_hfi_table_ids'] == [15, 3] and build_report['gpu_hfi_query_id'] is None
    hfi_tables = json.loads(Path(__file__).with_name('hfi-protocol-source.json').read_text())
    for name, expected in hfi_tables['files'].items():
        assert digest((Path(__file__).parent / name).read_bytes()) == expected
    hfi_profile = json.loads((ANALYSIS / 'hfi-profile.json').read_text())
    assert len(hfi_profile['all_four_power_profiles_share_selected_opp']) == 4
    assert hfi_profile['gpu_opp_hz'] == 222000000 and hfi_profile['gmu_opp_hz'] == 475000000
    assert not hfi_profile['passive_table_upload_only'] and hfi_profile['core_fw_start_enabled']
    assert not hfi_profile['full_dvfs_table'] and hfi_profile['ap_bcm_bandwidth_vote']
    assert digest((DEVICE / 'artifacts/current/run138/UniXNU-fairlady-run138-hfi-tables-boot.img').read_bytes()) == '73100de18fe9f2e43d82adf2000b66e68f6bb745f251501b356224b8e7ea7884'
    future = json.loads((ANALYSIS / 'future-start-audit.json').read_text())
    assert future['selected_path'] == 'Gen8.2.1 AP-ring candidate'
    assert future['common_perf_bw_prefix_verified'] and future['unsupported_start_services_refused']
    assert not future['unsupported_full_start_enabled'] and not future['gpu_acceleration_enabled']
    assert not future['hwsched_control_and_core_prefix_enabled'] and future['core_fw_start_enabled']
    assert future['h2f_start_enabled'] and future['expected_acks'] == 4
    assert future['vrb_context_metadata_enabled'] and future['queue_priorities'] == [0, 0, 0]
    assert digest((DEVICE / 'artifacts/current/run139/UniXNU-fairlady-run139-hfi-protocol-boot.img').read_bytes()) == '294d420b1429d6aa2f63aca11ff5001ae141c5400f10eb568551e1fbe2b30ed9'
    assert build_report['gpu_hfi_start_commands'] == [15, 3, 14, 10]
    assert build_report['gpu_hfi_core_fw_start_enabled'] and build_report['gpu_hfi_start_enabled']
    assert build_report['gpu_hfi_priorities'] == [0, 0, 0]
    for name in ('actual_sqe_context_and_live_slice_vrb_exercised', 'hwsched_kprof_core_five_commands_and_per_phase_errors_exercised'):
        assert host[name]
    assert digest((DEVICE / 'artifacts/current/run140/UniXNU-fairlady-run140-hwsched-core-boot.img').read_bytes()) == '5c51714827dfe1ffea52c9339b7e2d3eb91f5480b39ca848ca24fe9cf5968243'
    for name in ('immutable_4263_page_service_heaps_and_all_ecats_exercised',
                 'real_inactive_gpu_tables_permissions_alignment_and_retention_exercised',
                 'start_six_command_services_all256_queue_positions_exercised',
                 'runtime_health_late_ack_and_fault_reset_exercised'):
        assert host[name], name
    assert digest((DEVICE / 'artifacts/current/run151/UniXNU-fairlady-run151-pre-sqe-boot.img').read_bytes()) == 'bec3f70024ab79b87581f4e6d6a67cc218ab8efa965cecc1695bd6395ab9c046'
    assert digest((DEVICE / 'artifacts/current/run152/UniXNU-fairlady-run152-sqe-handoff-boot.img').read_bytes()) == 'bd36938b17018602450fdab1a27f5bda4132600077a7a367da18bf7eb552321a'
    assert digest((DEVICE / 'artifacts/current/run153/UniXNU-fairlady-run153-gpu-context-boot.img').read_bytes()) == '483872accd7c171a5b0a3ab1d9d2b34f4635a97f19ce72a68e3576c48a3728cc'
    for run in (106, 107, 108, 109, 110, 111, *range(113, 160)):
        report = json.loads((DEVICE / f'out/current/run{run}/analysis/source-snapshot-validation.json').read_text())
        assert digest((DEVICE / report['path']).read_bytes()) == report['sha256']
    services = json.loads((ANALYSIS / 'service-audit.json').read_text())
    assert services['gmu_pages'] == 4263 and services['gmu_instruction_pages'] == 138
    assert not services['live_gmu_page_table_mutation'] and services['gpu_context_or_stream_activated']
    assert build_report['gpu_service_heap_bytes'] == 16777216 and build_report['gpu_runtime_poll_ms'] == 10
    assert not build_report['gpu_shared_gpu_tables_inactive'] and build_report['gpu_active_mmu_enabled']
    assert b'GMUB s=12/0 fw=%x ack=%u mem=%u/%uK cn=%u rst=%u' in kernel
    runpy.run_path(str(Path(__file__).with_name('catalog-audit.py')))['main']()
    assert digest((DEVICE / 'artifacts/current/run141/UniXNU-fairlady-run141-hfi-start-boot.img').read_bytes()) == 'e075c990b5a29f428dfa8c82ef79c497e74e4b2d127b01db39b9a538e13e2e64'
    for name in ('gpu_complete_cp_execution_sequence_and_ten_failure_phases_exercised',
                 'real_zap_elf_metadata_pas13_resume_and_auth_failure_exercised',
                 'gpu_sid0_and_exec_pte_validation_preserves_sid5_bank20',
                 'owned_only_raw_gpu_packets_and_device_written_fence_exercised'):
        assert host[name], name
    assert b'GPUX s=%u/0 cb=%u hw=%u/%u cp=%u zap=%u fence=%x' in kernel
    patch = Path(__file__).with_name('gpu-checkpoint.patch')
    subprocess.run(['git', 'apply', '--reverse', '--check', '--directory=' + str((OUTPUT / 'boot-progress').relative_to(DEVICE)), str(patch)], cwd=DEVICE, check=True)
    assert b'GPUX live s=%u %s=%x v=%llx' in kernel
    assert not build_report['gpu_renderer_user_abi_enabled']
    assert build_report['gpu_ap_bus_vote_before_cm3'] and build_report['gpu_ap_bus_retained']
    assert build_report['gpu_ap_bus_ddr_level'] == 11 and build_report['gpu_ap_bus_average_bandwidth'] == 0
    assert b'GPUX live s=%u %s=%x v=%llx B=%u' in kernel
    assert b'GPUB s=%u/%d B=%u L=%u t=%x ack=%x st=%x irq=%x rst=%u' in kernel
    assert b'GPUQ %s %u/%d ret=%u ctl=%x/%x wp=%x B=%u n=%u fs=%x' in kernel
    assert build_report['gpu_gx_status_word'] == 0x1f7e8
    assert build_report['gpu_gx_power_clock_off_mask'] == 3
    assert build_report['gpu_gx_reset_register_not_used_as_power']
    assert build_report['gpu_full_gx_write_window_words'] == 0xdc00
    assert host['gpu_lease_guards_before_oob_after_power_loss_and_reset_exercised']
    assert host['vendor_ahb_timeout_before_timer_and_five_readbacks_exercised']
    assert host['gpu_checkpoint_single_row_changed_glyph_and_panic_gate_exercised']
    assert host['gpu_checkpoint_cleared_on_all_worker_returns_exercised']
    assert host['gpu_ucode_actual_allocator_readonly_unprivileged_instruction_ecats_exercised']
    assert host['gpu_raw_pending_busy_poll_and_capture_no_gx_exercised']
    assert not build_report['gpu_ucode_privileged_only']
    assert build_report['gpu_unprivileged_ucode_instruction_ecats'] and build_report['gpu_raw_busy_poll_ao_only']
    assert host['gpu_cp_smmu_aperture_exact_args_resume_failure_and_pre_cp_gate_exercised']
    assert host['actual_raw_queue_publication_and_doorbell_checkpoint_order_exercised']
    assert build_report['gpu_cp_smmu_aperture_required']
    assert build_report['gpu_cp_smmu_aperture_function'] == 0x42000c1b
    assert digest((DEVICE / 'artifacts/current/run145/UniXNU-fairlady-run145-cp-start-boot.img').read_bytes()) == '6e4b679a27fb16cf4d384ce7390002bb19ddeb973dd86a0674a1e74982aeedfa'
    assert digest((DEVICE / 'artifacts/current/run144/UniXNU-fairlady-run144-gx-guard-boot.img').read_bytes()) == '42d60e97e0a709f2f86787cd4b5246c907f5f6b7fff265a5e5c2e798d7ac535a'
    dump = runpy.run_path(str(Path(__file__).with_name('dump-audit.py')))['main']()
    assert not dump['decryption_performed'] and not dump['crash_root_cause_proven']
    assert build_report['gpu_ahb_timeout_control'] == 0x1b11
    assert build_report['gpu_ahb_timeout_registers'] == 5
    assert build_report['gpu_failure_gx_reads_require_live_lease']
    assert digest((DEVICE / 'artifacts/current/run143/UniXNU-fairlady-run143-gx-status-boot.img').read_bytes()) == '5fcae13cb71005978a245eda8b6cffd81063f3c5996177a14683a03fad91f076'
    assert host['actual_gpu_mmio_adapter_all206_writes_and_gx_states_exercised']
    assert host['run142_bcr_false_power_gate_and_dropped_high_writes_reproduced']
    assert digest((DEVICE / 'artifacts/current/run142/UniXNU-fairlady-run142-gpu-exec-boot.img').read_bytes()) == 'b5f126f4cd699834563a1987bffc139a760cdd8245f382fc4013fe1d1320ce89'
    full_audit = runpy.run_path(str(Path(__file__).with_name('full-start-audit.py')))['main']()
    for name in ('gpu_halt_release_verified', 'gpu_bank0_reserved_verified',
                 'gpu_unused_protection_cleared_verified', 'gpu_fresh_ring_and_image_verified'):
        assert full_audit[name], name
    assert full_audit['aqe_register_and_negotiation_contract_verified'] and not full_audit['crash_root_cause_proven']
    assert full_audit['nonsecure_csw_kind4_enabled'] and full_audit['service_pool_bytes'] == 2097152
    assert host['aqe_explicit_disable_ack_start_all256_offsets_and_profile_gate_exercised']
    assert host['aqe_disable_secure_request_and_negative_ack_still_fail_closed']
    assert not build_report['gpu_aqe_feature_enabled'] and not build_report['gpu_aqe_feature_explicitly_configured']
    assert build_report['gpu_hfi_feature_values'] == []
    assert host['csw_kind4_exact_photographed_request_and_real_gpu_pte_pages_exercised']
    assert host['csw_start_all256_offsets_secure_and_oversize_refusal_exercised']
    assert host['run147_nonsecure_csw_false_refusal_reproduced']
    assert full_audit['register_writes'] == 206 and full_audit['context_bad_max_words'] == 255
    report = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel), source_kernel_sha256=digest(native),
        gpu_ap_ring_smoke_enabled=False, gpu_ap_hwsched_enabled=False, gpu_owned_raw_cp_smoke_enabled=False,
        original_29_components_and_codeless_driver_preserved=True, exact_final_207_slot_hid_abi_verified=True,
        owned_code_unchanged_by_late_registration=True, correct_run36_firmware_and_boot_layout=True,
        unchanged_keys_display_keystore_archives=True, unchanged_initial_var_208_adt_trust_seed=True,
        new_boot_arguments=[], scoped_gpio9_avdd_and_vddi=True,
        gpu_hardware_and_firmware_profile_audited=True, gpu_preflight_enabled=True, native_ufs_rebuilt=True,
        gpu_mmio_accesses='GPUCC/GCC clock config, GPU CX GBIF/GMU coldboot/HFI queues, GMU TCM/reset/CX timer, GPU SMMU/QTB500/SID5/HFI, command DB, AP RSC and read-only GICD',
        gpu_mmio_writes='GPUCC/GMU coldboot/cache/IRQ masks/CX timer, GPU CX GBIF, GPU SMMU/QTB500/SID5/HFI queues/VRB/trace AP RSC active CX/MX votes and GCC GPU divided-export bit16 plus AP GPLL0 vote bit0',
        gpu_arc_rail_vote_enabled=True, gpu_arc_boot_floor=0x180, rpmh_touch_gpu_serialized=True,
        gpu_arc_tcs_completion_irq_enabled=True, gpu_arc_gic_spi37_must_remain_disabled=True, gpu_arc_gic_read_only=True,
        gpu_secure_cx_init_request=9, gpu_cx_timer_seed_enabled=True, gpu_clock_rate_programmed=True,
        gpu_clock_nominal_hz=[475000000, 150000000], gpu_clock_frequency_measured=False,
        gpu_pll_cold_lval_verify_mask=0x00ffffff, gpu_pll_alpha_verify_mask=0xffff,
        gpu_pll_opaque_config_exact_readback_required=False, gpu_pll_unused_process_byte_required=False,
        gpu_shared_gpll0_retuned=False, gpu_shared_gpll0_vote_changed=True, gpu_shared_gpll0_vote_enabled=True,
        gpu_shared_gpll0_vote_register=0x52020, gpu_shared_gpll0_vote_bit=0, gpu_export_vote_bit=16,
        gpu_counter_instruction_separator='newline', touch_identity_paired_stable_reads=2,
        gpu_cx_timer_live_offsets=[0x47100, 0x47104], gpu_cx_timer_seed_offsets=[0x67200, 0x67204],
        touch_legacy_gpio_subtypes=[1, 9],
        gpu_engine_register_window_touched=True, gpu_cx_gbif_only=False, gpu_gx_engine_commands_enabled=True, gpu_gmu_window_touched=True,
        gpu_firmware_uploaded=True, gpu_gmu_tcm_loaded=True, gpu_gmu_ddr_blocks_deferred=False,
        gpu_gmu_ddr_prealloc_regions=7, gpu_gmu_ddr_regions=19, gpu_gmu_ddr_pages=4263, gpu_gmu_ddr_copy_bytes=113288,
        gpu_gmu_atos_test_enabled=True, gpu_gmu_sid5_attached=True,
        gpu_gmu_sid5_temporary_route=False, gpu_gmu_atos_method='qcom-qtb500-ecats',
        gpu_gmu_bank_selection='unrouted-and-sctlr-m-clear', gpu_gmu_context_clear_before_programming=True,
        gpu_gmu_qtb500_pa_decode='field-get-bits63:12',
        gpu_hfi_prepared=True, gpu_hfi_controller_start_enabled=True, gpu_hfi_roundtrip_enabled=True,
        gpu_hfi_full_start_enabled=True, gpu_hfi_perf_bw_tables_enabled=True,
        gpu_aqe_feature_enabled=False, gpu_aqe_feature_explicitly_configured=False, gpu_hfi_feature_values=[],
        gpu_host_arena_uncached=True, gpu_vrb_bytes=4096, gpu_trace_bytes=16384,
        gpu_ap_ddr_bandwidth_floor_voted=True, gpu_hfi_query_id=None, gpu_hfi_query_type=None, gpu_hfi_table_ids=[15, 3], gpu_hfi_expected_acks=4, gpu_hfi_core_fw_start_enabled=True, gpu_hfi_start_enabled=True,
        gpu_gmu_service_heaps_immutable=True, gpu_shared_gpu_tables_inactive=False,
        gpu_active_mmu_enabled=True, gpu_runtime_poll_ms=10,
        gpu_hfi_start_commands=[15, 3, 14, 10], gpu_hfi_features=[], gpu_hfi_priorities=[0, 0, 0], gpu_vrb_context_from_sqe=True, gpu_hfi_queues=3, gpu_hfi_bytes=16384, gpu_log_bytes=65536,
        gpu_gmu_start_enabled=True, gpu_acceleration_enabled=False,
        gpi_dma_implemented=False, touch_runtime_success_unproven=True,
        six_row_hud_with_gpuppower_and_gmu_tcm_verified=True, ufs_first_error_and_end_preserved=True, actual_early_alignment_verified=True,
        root_reflash_required=False, old_release_snapshots_unchanged=True, phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
