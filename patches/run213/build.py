import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run213'
PREVIOUS = DEVICE / 'out/current/run212'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
USER = CURRENT / 'user'
BOOT = DEVICE / 'artifacts/current/run213/UniXNU-fairlady-run213-turnip-metal-boot.img'
SDK_OBJECTS = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, cwd=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def prepare():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite Run212 release')
    CURRENT.mkdir(parents=True, exist_ok=True)
    ANALYSIS.mkdir(exist_ok=True)
    (OUTPUT / 'kernel').mkdir(parents=True, exist_ok=True)
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    os.environ['TMPDIR'] = str(CURRENT)
    before = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    assert digest(PREVIOUS / 'build/fairlady/kernel/kernel.macho') == before['source_kernel_sha256']
    for name, expected in before['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    assert digest(DEVICE / 'artifacts/current/run212/UniXNU-fairlady-run212-turnip-metal-boot.img') == '964dc48a17dc8a47ecda4fdfa243283106e913ae355719990f9c344606a38f2e'
    for folder in ('adt', 'owner-policy', 'data', 'initial-var', 'boot-progress', 'gpu', 'native-ufs', 'xnu-source'):
        shutil.copytree(PREVIOUS / 'build/fairlady' / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for source in PATCHES.iterdir():
        if source.suffix in ('.cpp', '.c', '.h', '.inc') and not source.name.endswith('-test.cpp') and source.name not in ('gpu-probe.c', 'gpu-crash.c'):
            shutil.copy2(source, OUTPUT / 'gpu' / source.name)
    iokit = OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp'
    assert iokit.read_bytes() == (PREVIOUS / 'build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_bytes()
    console = OUTPUT / 'boot-progress/BootProgress.c'
    console.write_bytes(console.read_bytes().replace(b'RUN212', b'RUN213'))
    display = OUTPUT / 'display'
    display.mkdir(exist_ok=True)
    shutil.copy2(PATCHES / 'FairladyDisplay.cpp', display / 'FairladyDisplay.cpp')
    for name in ('DisplayTrace.h', 'SwapPathTrace.h'):
        shutil.copy2(DEVICE / 'out/current/run107/build/fairlady/display' / name, display / name)
    packer = OUTPUT / 'adt/build-image.py'
    assert packer.read_text().count("    additions.append('fairlady-gpu-scanout=1')") == 1
    assert packer.read_text().count("    additions.append('sheng-early-retire=0')") == 1
    runpy.run_path(str(PATCHES / 'build-turnip.py'))['main']()
    runpy.run_path(str(PATCHES / 'build-runtime.py'))['main']()
    runpy.run_path(str(PATCHES / 'build-user.py'))['main']()
    runpy.run_path(str(PATCHES / 'reuse-policy.py'))['main'](command)
    security = OUTPUT / 'security'
    security.mkdir(exist_ok=True)
    original = PATCHES / 'reference/mac_file.c'
    assert digest(original) == 'd09abe292f6a7720e955772c62fcd89e12dc78fcc64fe69c9182823ccfd9217d'
    shutil.copy2(original, security / 'mac_file.c')
    command('library-mmap-source-patch', ['git', 'apply', '--directory=' + str(security.relative_to(DEVICE)),
                                          str(PATCHES / 'library-mmap.patch')])
    original = PATCHES / 'reference/ipc_kobject.c'
    assert digest(original) == 'e7502c5fbe221af692a81967a573a78e7d415fd76aa4c7dc6de232dfdf0f2bf2'
    osfmk = OUTPUT / 'osfmk'
    osfmk.mkdir(exist_ok=True)
    shutil.copy2(original, osfmk / 'ipc_kobject.c')
    command('native-kobject-source-patch', ['git', 'apply', '--directory=' + str(osfmk.relative_to(DEVICE)),
                                           str(PATCHES / 'native-kobject.patch')])
    return before


def compile_objects():
    records = []
    for name, filename, recipe_name, language, subsystem in (
        ('gmu-memory', 'gpu/GmuMemory.cpp', 'gmu-memory', '-xc++', 'iokit'),
        ('gmu-boot', 'gpu/GmuBoot.cpp', 'gmu-boot', '-xc++', 'iokit'),
        ('gpu-user', 'gpu/GpuUser.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('userclient', 'xnu-source/iokit/Kernel/IOUserClient.cpp', 'userclient', '-xc++', 'iokit'),
        ('gpu-start', 'gpu/GpuStart.cpp', 'gpu-start', '-xc++', 'iokit'),
        ('gpu-probe-launch', 'gpu/GpuProbeLaunch.c', 'gpu-probe-launch', '-xc', 'bsd'),
        ('task-import', 'gpu/GpuTaskImport.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('gpu-present', 'gpu/GpuPresent.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('gpu-scanout', 'gpu/GpuScanout.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('display', 'display/FairladyDisplay.cpp', 'gpu-user', '-xc++', 'iokit'),
        ('console', 'boot-progress/BootProgress.c', 'console', '-xc', 'osfmk')):
        recipe = next(DEVICE / 'out/current' / run / 'analysis' / (recipe_name + '-compile-command.json')
                      for run in ('run181', 'run180')
                      if (DEVICE / 'out/current' / run / 'analysis' / (recipe_name + '-compile-command.json')).exists())
        arguments = json.loads(recipe.read_text())
        source = OUTPUT / filename
        arguments[arguments.index(language) + 1] = str(source)
        target = OUTPUT / 'kernel/IOUserClient.cpo' if name == 'userclient' else source.with_suffix('.o')
        arguments[arguments.index('-o') + 1] = str(target)
        cleaned = []
        index = 0
        while index < len(arguments):
            if arguments[index] in ('-MD', '-MMD'):
                index += 1
            elif arguments[index] == '-MF':
                index += 2
            else:
                cleaned.append(arguments[index])
                index += 1
        arguments = cleaned
        arguments[1:1] = ['-I' + str(USER), '-I' + str(OUTPUT / 'gpu'), '-I' + str(OUTPUT / 'boot-progress')]
        for index, argument in enumerate(arguments):
            if index and arguments[index - 1] == '-include' and Path(argument).name == 'GmuMemoryAccess.h':
                arguments[index] = str(OUTPUT / 'gpu/GmuMemoryAccess.h')
        if name == 'display': arguments += ['-DXNU_FAIRLADY_SWAP_PATH=1', '-I' + str(OUTPUT / 'display')]
        dependency = ANALYSIS / (name + '-dependencies.d')
        arguments += ['-MMD', '-MF', str(dependency)]
        command(name + '-compile', arguments, SDK_OBJECTS / subsystem / 'DEVELOPMENT')
        for path in dependency.read_text().replace('\\\n', ' ').split()[1:]:
            if '/build/fairlady/gpu/' in path:
                assert path.startswith(str(OUTPUT / 'gpu') + '/'), path
            if Path(path).name in ('ProbeIdentity.generated.h', 'TurnipIdentity.generated.h', 'GpuAddon.generated.h'):
                assert path.startswith(str(USER) + '/'), path
        records.append(target)
    recipe = json.loads((PATCHES / 'reference/mac_file-compile.json').read_text())
    old = str(DEVICE / 'out/run69-build/fairlady/tree')
    new = str(DEVICE / 'out/build-support/xnu-sdk')
    arguments = [argument.replace(old, new) for argument in recipe['arguments']]
    source = OUTPUT / 'security/mac_file.c'
    target = OUTPUT / 'kernel/mac_file.o'
    arguments[arguments.index('-xc') + 1] = str(source)
    arguments[arguments.index('-o') + 1] = str(target)
    arguments[1:1] = ['-I' + str(OUTPUT / 'gpu')]
    arguments += ['-MMD', '-MF', str(ANALYSIS / 'library-mmap-dependencies.d')]
    command('library-mmap-compile', arguments, SDK_OBJECTS / 'security/DEVELOPMENT')
    records.append(target)
    recipe = json.loads((PATCHES / 'reference/ipc_kobject-compile.json').read_text())
    arguments = [argument.replace(old, new) for argument in recipe['arguments']]
    source = OUTPUT / 'osfmk/ipc_kobject.c'
    target = OUTPUT / 'kernel/ipc_kobject.o'
    arguments[arguments.index('-xc') + 1] = str(source)
    arguments[arguments.index('-o') + 1] = str(target)
    cleaned = []
    index = 0
    while index < len(arguments):
        if arguments[index] in ('-MD', '-MMD'):
            index += 1
        elif arguments[index] == '-MF':
            index += 2
        else:
            cleaned.append(arguments[index])
            index += 1
    arguments = cleaned
    arguments[1:1] = ['-I' + str(OUTPUT / 'gpu')]
    arguments += ['-MMD', '-MF', str(ANALYSIS / 'native-kobject-dependencies.d')]
    command('native-kobject-compile', arguments, SDK_OBJECTS / 'osfmk/DEVELOPMENT')
    records.append(target)
    return records


def main():
    before = prepare()
    frozen = {str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
              if path.is_file() and path.suffix in ('.py', '.cpp', '.cc', '.c', '.h', '.patch', '.inc', '.mm', '.rs')}
    records = compile_objects()
    if '--compile-only' in sys.argv:
        return
    runpy.run_path(str(PATCHES / 'test.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-policy.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-native-report.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-metal-message.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-library.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-mmap.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-native-memory.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-turnip.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-sync.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-progress.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-crash.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-panic.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-kobject.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-native-control.py'))['main']()
    runpy.run_path(str(PATCHES / 'test-native-packet.py'))['main']()
    for name, expected in frozen.items():
        assert digest(DEVICE / name) == expected, name
    (ANALYSIS / 'source-freeze.json').write_text(json.dumps(frozen, indent=2) + '\n')
    archives = []
    for folder, name in (('gpu', 'libFairladyGpu.a'), ('boot-progress', 'libBootProgress.a'), ('display', 'libNativeLegacyDisplay.late.a')):
        target = OUTPUT / folder / name
        baseline = PREVIOUS / 'build/fairlady'
        shutil.copy2(baseline / folder / name, target)
        command(folder + '-archive', ['xcrun', 'ar', 'rcs', str(target)] +
                [str(path) for path in records if path.parent == target.parent])
        archives.append(target)
    filelist = OUTPUT / 'kernel/link.filelist'
    previous_list = (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text().splitlines()
    assert sum(Path(name).name == 'IOUserClient.cpo' for name in previous_list) == 1
    assert sum(Path(name).name == 'mac_file.o' for name in previous_list) == 1
    assert sum(Path(name).name == 'ipc_kobject.o' for name in previous_list) == 1
    replacements = {name: str(OUTPUT / 'kernel' / name) for name in ('IOUserClient.cpo', 'mac_file.o', 'ipc_kobject.o')}
    filelist.write_text('\n'.join(replacements.get(Path(name).name, name) for name in previous_list) + '\n')
    arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for target in archives:
        baseline = PREVIOUS / 'build/fairlady'
        old = '-Wl,-force_load,' + str(baseline / target.relative_to(OUTPUT))
        assert arguments.count(old) == 1
        arguments[arguments.index(old)] = '-Wl,-force_load,' + str(target)
    for folder, archive, original in (
        ('native-ufs', 'libNativeUfs.a', PREVIOUS / 'build/fairlady/native-ufs/libNativeUfs.a'),
        ('owner-policy', 'libVerifiedRootProbe.a', PREVIOUS / 'build/fairlady/owner-policy/libVerifiedRootProbe.a')):
        old = '-Wl,-force_load,' + str(original)
        target = OUTPUT / folder / archive
        assert arguments.count(old) == 1
        arguments[arguments.index(old)] = '-Wl,-force_load,' + str(target)
        archives.append(target)
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in archives:
                reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute():
            reused.add(argument)
    for name in ('native-ufs/libNativeUfs.a', 'owner-policy/libVerifiedRootProbe.a'):
        reused.add(str(OUTPUT / name))
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, SDK_OBJECTS)
    stripped_debug = runpy.run_path(str(PATCHES / 'strip-kernel.py'))['main'](
        OUTPUT / 'kernel/kernel.macho', ANALYSIS, command)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = dict(before['source_sha256'])
    sources.update({str(path.relative_to(DEVICE)): digest(path) for folder in (OUTPUT, USER)
                    for path in folder.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.cc', '.h', '.py', '.S', '.inc', '.patch')})
    sources.update(frozen)
    renderer = json.loads((ANALYSIS / 'turnip-build.json').read_text())
    sources.update(json.loads((PATCHES / 'reference/control-inputs.json').read_text()))
    sources.update(json.loads((PATCHES / 'reference/framing-inputs.json').read_text()))
    sources.update(renderer['source_sha256'])
    sources.update(json.loads((ANALYSIS / 'runtime-build.json').read_text())['source_sha256'])
    sources[renderer['compiled_source']] = renderer['compiled_source_sha256']
    for name in ('mac_file-compile.json', 'ipc_kobject-compile.json', 'renderer-reuse.json', 'control-inputs.json', 'framing-inputs.json'):
        reference_recipe = PATCHES / 'reference' / name
        sources[str(reference_recipe.relative_to(DEVICE))] = digest(reference_recipe)
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
        exact_native_owner_bo_map2863_unmap2864_kobject_denial_exception=True,
        original_kobject_policy_callback_always_evaluated=True,
        non_kern_denied_results_and_all_unrelated_kobject_calls_preserved=True,
        original_generated_mig_validation_task_port_conversion_and_iokit_mapping_preserved=True,
        real_turnip_sync_backend_and_rust_bridge_rebuilt_and_resigned=True,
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
        real_turnip_internal_cpu_map_raw_rpc_and_shape_error_export=True,
        turnip_short_successful_map_rollback_before_cpu_lease_drop=True,
        native_owned_bo_named_pageable_object_pinned_before_cpu_and_gpu_maps=True,
        native_owned_cpu_kernel_and_user_maps_write_combine_no_device_alias=True,
        native_cpu_map_task_flags_and_actual_transport_result_checked=True,
        exact_signed_probe_and_turnip_library_private_mmap_sandbox_exception=True,
        all_mac_callbacks_and_non_sandbox_denials_preserved=True, no_writable_executable_mmap_grant=True,
        packed_original_signed_policy_storage=True, native_phase_uses_audited_empty_vm_not_fixed_boot_test_counters=True,
        kernel_debug_metadata_stripped=True, linked_unstripped_kernel_sha256=stripped_debug['unstripped_sha256'],
        code_data_addresses_permissions_and_contents_unchanged_by_strip=True,
        changed_objects=[path.name for path in records], baseline_manifest='out/current/run212/analysis/source-build.json',
        baseline_manifest_sha256=digest(PREVIOUS / 'analysis/source-build.json'),
        persistent_own_task_iosurface_import_enabled=True, imported_physical_pages_individually_mapped=True,
        dual_context_tlb_sync_preserved=True, fence_page_private_not_in_surface=True,
        physical_cache_clean_invalidate_before_and_after_dma=True,
        original_private_bo_path_preserved=True, exact_root_probe_iokit_grant_preserved=True,
        iosurface_grant_exact_provider_client_type_current_task_and_signed_identity=True,
        required_entitlements_and_other_services_unchanged=True,
        actual_iosurface_method_status_returned_to_probe=True,
        mach100_grant_only_signed_probe_owned_surface_lock_unlock=True,
        no_other_mach_trap_or_iokit_client_policy_changed=True,
        ufs_read_deadline_seconds=30, ufs_no_retry_reset_or_quarantine_relaxation=True,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'), source_sha256=sources,
        cpu_scanout_path_and_touch_preserved=True, panic_canvas_reverted=True,
        completed_gpu_surface_pixels_copied_into_owned_present_tiles=True,
        bounded_user_canonical_pm4_indirect_submission_enabled=True,
        canonical_user_words=45, indirect_buffer_words=36, raw_envelope_words=15,
        bounded_multi_ib_batch_enabled=True, batch_ib_counts=[1, 2, 3, 4, 4, 3, 2, 1],
        batch_raw_envelope_words=[15, 19, 23, 27], batch_completed_ibs=20,
        immutable_command_resources=10, commands_reused_after_user_upload_overwrite=True,
        persistent_gpu_command_suballocations_enabled=True, command_uploads=10, persistent_gpu_command_ibs=20,
        command_arena_original_mapped_ring_third_page=True, command_arena_bytes=4096,
        per_submit_command_staging_disabled_for_batches=True, command_gpu_memory_unchanged_between_submissions=True,
        typed_resource_layout_and_2d_rectangle_render_interface=True, fgpu_abi=11,
        variable_surface_pages_up_to=1025, private_bo_allocation_bytes_up_to=4198400,
        surface_allocation_bytes_up_to=4198400, max_width=2048, max_height=2048, max_row_bytes=8192,
        layout_offset_and_pitch_padding_prefix_and_trailing_guard_validated=True,
        user_resource_layouts=4, user_render_programs=8, user_render_frames=12, user_render_ibs=24,
        total_persistent_gpu_command_uploads=36, total_persistent_ibs=54, total_gpu_command_frees=36,
        generic_resource_snapshots_copy_actual_downsampled_gpu_pixels=True,
        four_resources_simultaneously_resident_with_stable_distinct_gpu_addresses=True,
        lower_gpu_aperture_bytes=67108864, lower_gpu_table_pages=34, per_resource_gpu_stride_bytes=16777216,
        generic_owned_bo_backing_dynamically_allocated_separately_from_legacy_pool=True,
        signed_owner_task_only_readonly_uncached_cpu_bo_mapping=True,
        cpu_map_descriptor_length_excludes_private_fence_and_other_resources=True,
        user_direct_bo_maps=3, max_resident_resources=4, interleaved_peer_pixels_and_guards_checked=True,
        resource_readback_cache_work_linear_and_late_damage_checked=True,
        gpu_texture_source_and_1_to_4_layer_composition_enabled=True,
        typed_scene_copy_crop_and_premultiplied_source_over=True,
        composition_frames=4, composition_ibs=10, sealed_source_iosurfaces=2,
        composition_width=512, composition_height=384, composition_pitch=2112,
        composition_immutable_53_word_bodies_and_source_target_lifetimes=True,
        cpu_does_not_render_or_blend_output=True, output_readonly_mapping_and_cpu_scanout_copy=True,
        total_resource_creations=7, total_resource_waits=16, total_accepted_snapshots=24,
        no_shader_or_metal_registration_enabled=True,
        disjoint_complete_pixel_partitions_verify_every_ib_contribution=True,
        command_references_retired_only_after_explicit_device_fence_wait=True,
        parent_stream_only_thread_sync_and_completion_fence=True,
        idle_first_failure_reason_ao_and_private_fence_snapshot_enabled=True,
        explicit_owned_device_fence_validation_enabled=True,
        synchronous_submission_not_native_abi2_or_general_async_queue=True,
        original_uncached_ring_second_page_used_only_for_legacy_single_ib_staging=True,
        unknown_completion_retains_imports_references_and_staged_commands=True,
        probe_overlay_cpu_copy_and_continuous_system_frame_gpu_scanout_not_metal=True,
        physical_disk_write_enabled=False, renderer_enabled=True, hardware_tested=False,
        real_turnip_metal_offscreen_candidate=True, native_abi2_signed_probe_only=True,
        native_submission_uses_hwsched_not_ap_ring=True, native_submission_snapshot_and_private_fence=True,
        system_metal_plugin_registered=False, native_max_objects=128, native_gpu_va_bytes=64*1024**2,
        native_private_snapshot_bytes=1024**2+4096,
        actual_system_frame_continuous_gpu_scanout_enabled=True, no_cpu_pixel_copy_on_successful_gpu_frame=True,
        gpu_scanout_continuous_enabled=True, gpu_scanout_band_rows=256, early_retirement_disabled=True,
        gop_destination_only_registered_pe_video_mapping=True,
        system_surface_readonly_kernel_map_normalized_into_standard_pinned_descriptor=True,
        gpu_source_pages_readonly_and_shared_pa_source_supported=True,
        source_cache_maintenance_uses_real_mapping_and_distinguishes_cached_from_nc=True,
        original_failure_stage_detail_page_and_cache_attribute_preserved=True, unknown_dma_holds_original_swap_and_pins=True,
        bounded_owned_fence_panic_quiesce_preserves_original_renderer=True,
        hfi_serial_queue_drain_and_protocol_12bit_rollover_with_monotonic_counter=True,
        display_device_fence_32bit_not_16bit_and_exhaustion_before_submit=True,
        bounded_presubmit_busy_wait_no_unknown_dma_retry=True,
        trusted_full_frame_scanout_three_sources_and_gop_in_four_16mib_spans=True,
        public_resource_cap_and_smmu_context_routing_and_tcr_unchanged=True,
        lower_prepared_gpu_arena_extended_to_64mib_without_user_permission_expansion=True,
        frame_program_in_original_qualified_ring_second_page=True,
        one_15_word_raw_one_583_word_frame_ib_one_device_fence_for_1216x2640=True,
        source_descriptor_readonly_mapping_and_pin_cached_until_safe_eviction=True,
        three_retained_source_imports_with_bounded_lru_and_complete_owned_backing_match=True,
        fresh_descriptor_alias_reuse_requires_all_pinned_pas_attributes_bias_length_and_geometry_equal=True,
        physical_alias_cache_maintenance_once_per_phase_no_duplicate_flush=True,
        no_coherence_or_early_retirement_shortcut_adopted_without_hardware_proof=True,
        gop_gpu_mapping_resident_across_frames=True,
        reused_source_frames_have_no_map_unmap_or_tlb_mutation=True,
        source_cache_miss_only_one_unmap_and_one_map=True,
        adjacent_equivalent_vm_audit_ranges_coalesced_without_skipping_any_pte=True,
        source_gop_vm_references_held_through_fence_and_unknown_dma=True,
        scanout_ownership_excludes_late_probe_sessions_from_mutating_resident_state=True,
        scanout_import_gpu_verify_worker_stage_timings=True,
        performance_or_60fps_not_hardware_qualified=True)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run213_pack'}
    packer = OUTPUT / 'adt/build-image.py'
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    namespace['TRUST'] = USER / 'owner-trust.bundle'
    namespace['TRUST_SHA256'] = digest(namespace['TRUST'])
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    identity = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))['IDENTITY']
    namespace['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
        prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
        owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=identity)
    for name, expected in sources.items():
        assert digest(DEVICE / name) == expected, name
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')
    runpy.run_path(str(PATCHES / 'verify.py'))['main']()
    print(str(BOOT), flush=True)


if __name__ == '__main__':
    main()
