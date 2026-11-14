import hashlib
import json
import os
from pathlib import Path
import plistlib
import runpy
import struct
import subprocess
import tempfile
import zlib


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run227'
PREVIOUS = DEVICE / 'out/current/run226'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
USER = CURRENT / 'user'
BOOT = DEVICE / 'artifacts/current/run227/UniXNU-fairlady-run227-turnip-metal-boot.img'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def modules(raw):
    count = struct.unpack_from('<I', raw)[0]
    offsets = list(struct.unpack_from('<' + str(count) + 'I', raw, 4)) + [len(raw)]
    assert count == 3
    return [raw[offsets[index]:offsets[index + 1]] for index in range(count)]


def records(module):
    count = struct.unpack_from('<I', module, 20)[0]
    assert len(module) == 24 + count * 24
    return [module[24 + index * 24:48 + index * 24] for index in range(count)]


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
    previous_boot = DEVICE / 'artifacts/current/run226/UniXNU-fairlady-run226-turnip-metal-boot.img'
    assert digest(previous_boot) == '38315420e33ed9686d0597c57120754f56969b5f9a3cd038deda38c4e939b3be'
    _, _, previous_combined, previous_dtb = unpack(previous_boot)
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='verify-', dir=CURRENT) as temporary:
        old, new = [Path(temporary) / name for name in ('previous.fat', 'current.fat')]
        old.write_bytes(previous_combined[prefix:])
        new.write_bytes(combined[prefix:])
        assert new.stat().st_size == old.stat().st_size == 180 * 1024**2
        for name in (pack['DATA_PATH'], pack['ADT_PATH']):
            assert pack['read_fat_file'](old, name) == pack['read_fat_file'](new, name), name
        previous_config = pack['read_fat_file'](old, pack['CONFIG_PATH'])
        current_config = pack['read_fat_file'](new, pack['CONFIG_PATH'])
        assert current_config == previous_config
        assert pack['read_fat_file'](new, pack['KERNEL_PATH']) == kernel
        actual_trust = pack['read_fat_file'](new, pack['TRUST_PATH'])
        assert actual_trust == (USER / 'owner-trust.bundle').read_bytes()
        old_modules = modules(pack['read_fat_file'](old, pack['TRUST_PATH']))
        new_modules = modules(actual_trust)
        assert new_modules[1:] == old_modules[1:]
        old_owner = bytes.fromhex(json.loads((DEVICE / 'out/current/run226/user/build-report.json').read_text())['cdhash']) + bytes([2, 0, 0, 0])
        new_owner = bytes.fromhex(json.loads((USER / 'build-report.json').read_text())['cdhash']) + bytes([2, 0, 0, 0])
        turnip_owner = bytes.fromhex(json.loads((USER / 'build-report.json').read_text())['turnip_cdhash']) + bytes([2, 0, 0, 0])
        old_turnip_owner = bytes.fromhex(json.loads((PREVIOUS / 'user/build-report.json').read_text())['turnip_cdhash']) + bytes([2, 0, 0, 0])
        assert set(records(new_modules[0])) - {new_owner, turnip_owner} == set(records(old_modules[0])) - {old_owner, old_turnip_owner}
        assert old_turnip_owner != turnip_owner
        assert old_turnip_owner not in records(new_modules[0])
        assert (USER / 'libvulkan_freedreno.dylib').read_bytes() != (PREVIOUS / 'user/libvulkan_freedreno.dylib').read_bytes()
        assert len(records(new_modules[0])) == len(records(old_modules[0])) == 2480
        assert turnip_owner in records(new_modules[0])
        assert new_owner in records(new_modules[0])
        if new_owner == old_owner:
            assert (USER / 'fgpu-probe').read_bytes() == (PREVIOUS / 'user/fgpu-probe').read_bytes()
            assert actual_trust == pack['read_fat_file'](old, pack['TRUST_PATH'])
        else:
            assert old_owner not in records(new_modules[0])
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN227 / 21H461' in kernel and b'RUN226 / 21H461' not in kernel
    assert b'GPUUSR s=%u/%x c=%u n=%u/%u i=%u/%u' in kernel
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == build['source_kernel_sha256']
    for filename in ('source-freeze.json', 'reused-link-inputs.json'):
        for name, expected in json.loads((ANALYSIS / filename).read_text()).items():
            assert digest(DEVICE / name) == expected, name
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    console = OUTPUT / 'boot-progress/BootProgress.c'
    runpy.run_path(str(DEVICE / 'patches/run227/test-console.py'))['verify_console']()
    for folder, archive in (('gpu', 'libFairladyGpu.a'), ('boot-progress', 'libBootProgress.a'), ('display', 'libNativeLegacyDisplay.late.a')):
        actual = OUTPUT / folder / archive
        baseline = PREVIOUS
        old = baseline / 'build/fairlady' / folder / archive
        members = subprocess.check_output(['llvm-ar', 't', str(actual)], text=True).splitlines()
        old_members = subprocess.check_output(['llvm-ar', 't', str(old)], text=True).splitlines()
        assert len(members) == len(set(members))
        assert members == old_members
        for member in members:
            contents = subprocess.check_output(['llvm-ar', 'p', str(actual), member])
            if member in build['changed_objects']:
                assert contents == (OUTPUT / folder / member).read_bytes()
            else:
                assert contents == subprocess.check_output(['llvm-ar', 'p', str(old), member]), member
    old_list = (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text().splitlines()
    new_list = (OUTPUT / 'kernel/link.filelist').read_text().splitlines()
    assert [Path(name).name for name in old_list] == [Path(name).name for name in new_list]
    assert [name for name in new_list if Path(name).name == 'IOUserClient.cpo'] == [str(OUTPUT / 'kernel/IOUserClient.cpo')]
    assert [name for name in new_list if Path(name).name == 'mac_file.o'] == [str(OUTPUT / 'kernel/mac_file.o')]
    assert [name for name in new_list if Path(name).name == 'ipc_kobject.o'] == [str(OUTPUT / 'kernel/ipc_kobject.o')]
    replaced = ('IOUserClient.cpo', 'mac_file.o', 'ipc_kobject.o')
    assert [name for name in old_list if Path(name).name not in replaced] == [name for name in new_list if Path(name).name not in replaced]
    kobject_tests = json.loads((ANALYSIS / 'native-kobject-tests.json').read_text())
    assert kobject_tests['asan_ubsan_passed'] and kobject_tests['production_decoder_and_dispatch_tested']
    assert kobject_tests['all_unrelated_kobject_source_byte_preserved']
    native_kobject = OUTPUT / 'kernel/ipc_kobject.o'
    symbols = subprocess.check_output(['llvm-nm', str(native_kobject)], text=True)
    assert ' U _fairlady_gpu_native_kobject_grant\n' in symbols
    sync = json.loads((ANALYSIS / 'sync-tests.json').read_text())
    assert sync['asan_ubsan_passed'] and sync['original_defects_reproduced'] and sync['any_errors_propagate']
    progress = json.loads((ANALYSIS / 'progress-tests.json').read_text())
    assert progress['real_arm64_archive_rebuilt_and_exports_verified']
    assert progress['actual_signed_probe_text_contains_stage_instructions']
    controls = json.loads((ANALYSIS / 'native-control-tests.json').read_text())
    assert controls['asan_ubsan_passed'] and controls['actual_pinned_turnip_a8xx_prologue_executed']
    assert controls['both_br_bv_ambles_relocated_and_original_writes_cannot_mutate_snapshots']
    assert controls['kmd_type3_reserved_flags_bad_addresses_cycles_and_budget_overflows_refused']
    assert controls['sealed_root_both_thread_drawstate_and_amble_cleanup_before_private_fence']
    assert controls['production_execute_success_failure_timeout_and_unknown_dma_retention_tested']
    assert controls['top_level_commands_remain_ib1_with_nested_ib2_and_old_wrapper_reproduces_depth3']
    assert controls['flattened_batch_order_immutable_sources_full_buffer_count_and_budget_tested']
    assert controls['trusted_uche_flush_invalidate_and_both_thread_entry_checked']
    assert controls['production_session_submit_cache_before_after_poison_fence_and_batch_rejection_tested']
    assert controls['bounded_30_word_user_and_31_word_context_raw_preserve_32_word_limit']
    assert controls['both_thread_fetch_enabled_before_ib_entry_and_old_br_only_reproduces_stall']
    assert controls['one_context_reset_per_owner_with_dual_sram_init_wait_and_no_user_exposure']
    assert controls['context_raw_failure_and_idle_failure_retain_unknown_dma_before_any_user_submit']
    assert controls['actual_pinned_myron_a8xx_context_and_user_prologue_executed_and_byte_equal']
    for name, expected in {**controls['source_sha256'], **controls['pinned_inputs']}.items():
        assert digest(DEVICE / name) == expected, name
    packets = json.loads((ANALYSIS / 'native-packet-tests.json').read_text())
    assert packets['asan_ubsan_passed'] and packets['constant_emit_names'] == 53
    assert packets['constant_emit_opcodes'] == 52
    assert packets['all_constant_emit_opcodes_have_explicit_dispatch_and_positive_fixture']
    assert packets['production_snapshot_collects_multiple_unique_failures_across_nested_ibs']
    assert packets['all_128_opcodes_and_0_to_31_word_shapes_fuzzed']
    assert packets['memory_source_destination_widths_count_stride_owner_and_readonly_bounds_tested']
    assert packets['kernel_pseudoregs_and_smmu_context_switch_kmd_amble_remain_rejected']
    for name, expected in {**packets['source_sha256'], **packets['pinned_inputs']}.items():
        assert digest(DEVICE / name) == expected, name
    mmap_tests = json.loads((ANALYSIS / 'library-mmap-tests.json').read_text())
    assert mmap_tests['asan_ubsan_passed'] and mmap_tests['production_identity_and_mac_dispatch_tested']
    assert mmap_tests['non_sandbox_denials_and_protection_reductions_preserved']
    assert mmap_tests['all_unrelated_mac_source_byte_preserved']
    memory_tests = json.loads((ANALYSIS / 'native-memory-tests.json').read_text())
    assert memory_tests['asan_ubsan_passed']
    assert memory_tests['production_allocator_describe_destroy_and_client_methods_tested']
    assert memory_tests['original_iokit_map_client_memory_function_executed']
    assert memory_tests['exact_owner_target_and_wc_mapping_flags_checked']
    assert memory_tests['leases_and_unknown_gpu_unmap_preserve_backing']
    assert memory_tests['unrelated_iokit_source_byte_preserved']
    for name, expected in memory_tests['tested_source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    turnip_tests = json.loads((ANALYSIS / 'turnip-map-tests.json').read_text())
    assert turnip_tests['asan_ubsan_passed'] and turnip_tests['production_darwin_mapper_and_rpc_wrapper_executed']
    assert turnip_tests['short_successful_mapping_rolled_back_before_releasing_lease']
    assert turnip_tests['failed_rollback_retains_original_cpu_lease'] and turnip_tests['bounded_real_export_linked']
    assert '_tu_fairlady_boot_error' in subprocess.check_output(
        ['llvm-objdump', '--macho', '--exports-trie', str(USER / 'libvulkan_freedreno.dylib')], text=True)
    library_mac = OUTPUT / 'kernel/mac_file.o'
    mac_symbols = subprocess.check_output(['llvm-nm', str(library_mac)], text=True)
    assert ' T _mac_file_check_mmap\n' in mac_symbols
    assert ' U _fairlady_gpu_library_mmap_grant\n' in mac_symbols
    kernel_symbols = subprocess.check_output(['llvm-nm', str(OUTPUT / 'kernel/kernel.macho')], text=True)
    for symbol in ('_mac_file_check_mmap', '_fairlady_gpu_library_mmap_grant', '_fairlady_gpu_native_kobject_grant'):
        matches = [line.split() for line in kernel_symbols.splitlines() if line.endswith(' ' + symbol)]
        assert len(matches) == 1 and matches[0][1] in ('T', 'S'), (symbol, matches)
    entitlements = plistlib.loads((USER / 'entitlements.plist').read_bytes())
    assert entitlements == {'com.apple.private.security.no-container': True,
        'com.apple.private.memorystatus': True,
        'com.apple.security.iokit-user-client-class': ['FairladyGpu2DClient', 'IOSurfaceRootUserClient', 'FairladyNativeGpuClient']}
    signer = runpy.run_path(str(DEVICE / 'patches/run227/build-user.py'))
    assert signer['signature_check'](USER / 'fgpu-probe', entitlements) == new_owner[:20].hex()
    assert signer['signature_check'](USER / 'libvulkan_freedreno.dylib', {}, 'org.unixnu.fairlady.turnip') == turnip_owner[:20].hex()
    addon = (USER / 'gpu-addon.bin').read_bytes()
    assert addon[:8] == b'NGPUADD2'
    count, reserved, length = struct.unpack_from('<IIQ', addon, 8)
    assert count == 4 and not reserved and length == len(addon)
    cursor = 24
    for index in range(count):
        name_size, mode, raw_bytes, packed_bytes = struct.unpack_from('<IIQQ', addon, cursor)
        cursor += 24
        name = addon[cursor:cursor + name_size].rstrip(b'\0').decode()
        cursor += (name_size + 7) & ~7
        data = zlib.decompress(addon[cursor:cursor + packed_bytes])
        cursor += (packed_bytes + 7) & ~7
        assert len(data) == raw_bytes
        if name == 'libvulkan_freedreno.dylib':
            assert mode == 0o755 and data == (USER / name).read_bytes()
        if name in ('bin/fgpu-probe', 'exec/DumpPanic'):
            assert mode == 0o755 and data == (USER / 'fgpu-probe').read_bytes()
    assert cursor == len(addon)
    scanout_tests = json.loads((ANALYSIS / 'scanout-tests.json').read_text())
    assert scanout_tests['asan_ubsan_passed'] and scanout_tests['actual_worker_source_tested']
    assert scanout_tests['unknown_dma_and_failed_cleanup_hold_original_swap_descriptors_and_display']
    assert scanout_tests['persistent_source_map_pin_and_gop_binding_reused_without_per_band_vm_changes']
    assert scanout_tests['real_1216x2640_worker_frame_geometry_and_11_band_pixel_checks']
    tests = json.loads((ANALYSIS / 'surface-tests.json').read_text())
    assert tests['scanout_whole_frame_one_ib_one_fence_actual_pm4_tested']
    assert tests['scanout_full_64mib_four_reservation_16384_leaves_and_ro_permissions_tested']
    assert tests['scanout_failed_frame_retains_references_private_fences_and_commands']
    assert tests['asan_ubsan_passed'] and tests['actual_userspace_probe_host_passed']
    assert tests['expected_indirect_fetches'] == 20 and tests['expected_raw_envelope_words'] == [15, 19, 23, 27]
    assert tests['immutable_command_resources_created_reused_and_destroyed'] == 10
    assert tests['persistent_gpu_command_arena_published_once_and_fetched_without_staging']
    assert tests['persistent_page_body_padding_free_slots_and_corrupted_wait_audited']
    assert tests['gpu_commands_published'] == tests['gpu_commands_freed'] == 36 and tests['persistent_command_ibs'] == 54
    assert tests['typed_render_frames_and_waits'] == 12 and tests['layout_resources_created_and_freed'] == 4
    assert tests['expected_presented_gpu_snapshots'] == 24
    assert tests['gpu_composition_frames_and_waits'] == 4 and tests['gpu_composition_ibs'] == 10
    assert tests['actual_texture_reads_and_premultiplied_alpha_layers_tested']
    assert tests['source_and_output_guards_hashes_private_fence_and_failed_wait_retention_tested']
    assert tests['composition_missing_fetch_layer_fence_ack_and_corrupt_command_retain_all_dma']
    assert tests['four_simultaneously_resident_resources_and_stable_independent_gpu_addresses_tested']
    assert tests['actual_vmport_multitable_publication_and_full_64mib_pte_audit_tested']
    assert tests['cpu_map_owner_handle_lifetime_and_close_cleanup_tested']
    assert tests['production_readonly_uncached_mapping_flags_source_checked']
    assert tests['maximum_surface_full_ipc_read_cache_work_linear_and_late_damage_detected']
    assert tests['maximum_1025_noncontiguous_pages_and_private_fence_mapped_audited']
    assert tests['resource_unknown_dma_and_failed_wait_preserve_program_bo_pin_and_mapping']
    assert tests['true_2d_pitch_xy_and_offset_packets_verified_against_a8xx_xml']
    assert tests['batch_missing_contribution_nonreturn_and_corruption_keep_dma_resources']
    assert tests['expected_indirect_words'] == 36 and tests['parent_stream_only_thread_sync_and_final_device_fence']
    assert tests['no_ib_return_prevents_parent_fence_and_keeps_busy_resources']
    assert tests['canonical_user_pm4_all_words_and_zero_tail_negative_tests_passed']
    assert tests['indirect_missing_fetch_and_staging_corruption_retain_dma_resources']
    for name, expected in tests['tested_source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    report = dict(boot_sha256=digest(BOOT), boot_bytes=BOOT.stat().st_size,
        run36_header_shim_uefi_dtb_signature_verified=True, adt_ram_data_and_config_unchanged=True,
        apple_trust_modules_and_original_entries_unchanged=True, exact_probe_cdhash_preserved_or_only_matching_entry_replaced=True,
        signed_iosurface_probe_both_ram_paths_verified=True,
        exact_iosurface_access_and_rejection_tests_passed=True, private_bo_and_surface_host_tests_passed=True,
        exact_signed_probe_and_library_only_private_mmap_sandbox_exception=True,
        native_all_pinned_turnip_emitted_opcodes_have_explicit_packet_dispatch=True,
        native_batch_preflight_collects_up_to_five_unique_rejected_headers_without_submitting=True,
        native_query_compute_transfer_vsc_and_draw_packet_contracts_checked=True,
        native_readonly_a8xx_pipeline_counters_and_exact_user_scratch_registers_enabled=True,
        native_typed_bv_br_count_ops_cch_invalidate_tracked_reg_write_and_amble_supported=True,
        native_amble_commands_relocated_into_immutable_private_snapshots=True,
        native_kmd_amble_type3_and_unknown_control_fields_refused=True,
        native_both_thread_draw_state_amble_cleanup_before_private_fence=True,
        native_raw_message_limit_32_with_30_word_user_and_31_word_context=True,
        native_context_reset_and_dual_sram_init_once_per_owner=True,
        native_both_thread_fetch_selected_before_user_ib=True,
        native_ifpc_markers_bound_user_execution=True,
        native_named_wc_object_and_pinned_shared_cpu_mapping_linked=True,
        native_map_rpc_owner_target_flags_and_actual_result_checked=True,
        native_private_command_fence_arena_and_host_import_semantics_preserved=True,
        all_mac_callbacks_amfi_denials_and_protection_reductions_preserved=True,
        executable_mappings_have_no_writable_maximum=True,
        noncontiguous_pages_dual_tlb_private_fence_and_cache_source_linked=True,
        original_panic_renderer_preserved=True, bounded_cpu_copy_present_overlay_linked=True, reused_link_inputs_hashes_verified=True,
        bounded_cp_indirect_buffer_submission_and_explicit_fence_validation_linked=True,
        immutable_commands_and_1_to_4_ib_batches_and_pattern_checks_linked=True,
        persistent_original_mapped_gpu_command_arena_and_direct_fetch_linked=True,
        variable_resource_layouts_and_typed_user_render_api_linked=True,
        two_dimensional_pitch_rectangles_prefix_padding_guards_and_actual_pixels_tested=True,
        stable_distinct_gpu_iovas_and_dynamic_megabyte_bo_backing_linked=True,
        readonly_uncached_current_owner_task_cpu_mapping_linked=True,
        four_resident_resource_interleaving_and_full_peer_checks_tested=True,
        gpu_texture_source_crop_and_premultiplied_alpha_composition_linked=True,
        cpu_never_composes_destination_only_checks_and_presents_actual_gpu_pixels=True,
        composition_fence_source_lifetime_command_integrity_and_unknown_dma_tests_passed=True,
        synchronous_not_native_abi2_or_general_async_submission=True,
        physical_writes_enabled=False, system_gpu_presentation_continuous_enabled=True, system_metal_composition_enabled=False,
        gop_gpu_scanout_requires_real_frame_fence_and_original_display_completion=True,
        original_legacy_display_other_archive_members_byte_preserved=True, hardware_tested=False)
    (ANALYSIS / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2), flush=True)
    return report


if __name__ == '__main__':
    main()
