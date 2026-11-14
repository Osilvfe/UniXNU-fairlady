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
CURRENT = DEVICE / 'out/current/run194'
PREVIOUS = DEVICE / 'out/current/run193'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
USER = CURRENT / 'user'
BOOT = DEVICE / 'artifacts/current/run194/UniXNU-fairlady-run194-gpu-scanout-boot.img'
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
        raise ValueError('Refuse to overwrite Run194 release')
    CURRENT.mkdir(parents=True, exist_ok=True)
    ANALYSIS.mkdir(exist_ok=True)
    (OUTPUT / 'kernel').mkdir(parents=True, exist_ok=True)
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    os.environ['TMPDIR'] = str(CURRENT)
    before = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    assert digest(PREVIOUS / 'build/fairlady/kernel/kernel.macho') == before['source_kernel_sha256']
    for name, expected in before['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    assert digest(DEVICE / 'artifacts/current/run193/UniXNU-fairlady-run193-gpu-compose-boot.img') == '8cb6b6acfc2b50b49d0678763c3069036b6631d66f022582a88e9cea75c06a89'
    for folder in ('adt', 'owner-policy', 'data', 'initial-var', 'boot-progress', 'gpu', 'native-ufs', 'xnu-source'):
        shutil.copytree(PREVIOUS / 'build/fairlady' / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for source in PATCHES.iterdir():
        if source.suffix in ('.cpp', '.c', '.h') and not source.name.endswith('-test.cpp') and source.name != 'gpu-probe.c':
            shutil.copy2(source, OUTPUT / 'gpu' / source.name)
    console = OUTPUT / 'boot-progress/BootProgress.c'
    console.write_bytes(console.read_bytes().replace(b'RUN193', b'RUN194'))
    subprocess.run(['git', 'apply', '--directory=' + str(console.parent.relative_to(DEVICE)),
                    str(PATCHES / 'scanout-console.patch')], cwd=DEVICE, check=True)
    display = OUTPUT / 'display'
    display.mkdir(exist_ok=True)
    shutil.copy2(PATCHES / 'FairladyDisplay.cpp', display / 'FairladyDisplay.cpp')
    for name in ('DisplayTrace.h', 'SwapPathTrace.h'):
        shutil.copy2(DEVICE / 'out/current/run107/build/fairlady/display' / name, display / name)
    packer = OUTPUT / 'adt/build-image.py'
    original_packer = packer.read_text()
    assert original_packer.count("    additions.append('sheng-gpu-addon=1')") == 1
    packer.write_text(original_packer.replace("    additions.append('sheng-gpu-addon=1')",
        "    additions.append('sheng-gpu-addon=1')\n    additions.append('fairlady-gpu-scanout=1')\n    additions.append('sheng-early-retire=0')"))
    runpy.run_path(str(PATCHES / 'build-user.py'))['main']()
    return before


def compile_objects():
    records = []
    for name, filename, recipe_name, language, subsystem in (
        ('gmu-memory', 'gpu/GmuMemory.cpp', 'gmu-memory', '-xc++', 'iokit'),
        ('gmu-boot', 'gpu/GmuBoot.cpp', 'gmu-boot', '-xc++', 'iokit'),
        ('gpu-user', 'gpu/GpuUser.cpp', 'gpu-user', '-xc++', 'iokit'),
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
            if Path(path).name in ('ProbeIdentity.generated.h', 'GpuAddon.generated.h'):
                assert path.startswith(str(USER) + '/'), path
        records.append(target)
    return records


def main():
    before = prepare()
    frozen = {str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
              if path.is_file() and path.suffix in ('.py', '.cpp', '.c', '.h', '.patch', '.inc')}
    records = compile_objects()
    if '--compile-only' in sys.argv:
        return
    runpy.run_path(str(PATCHES / 'test.py'))['main']()
    for name, expected in frozen.items():
        assert digest(DEVICE / name) == expected, name
    (ANALYSIS / 'source-freeze.json').write_text(json.dumps(frozen, indent=2) + '\n')
    archives = []
    for folder, name in (('gpu', 'libFairladyGpu.a'), ('boot-progress', 'libBootProgress.a'), ('display', 'libNativeLegacyDisplay.late.a')):
        target = OUTPUT / folder / name
        baseline = DEVICE / 'out/current/run107/build/fairlady' if folder == 'display' else PREVIOUS / 'build/fairlady'
        shutil.copy2(baseline / folder / name, target)
        command(folder + '-archive', ['xcrun', 'ar', 'rcs', str(target)] +
                [str(path) for path in records if path.parent == target.parent])
        archives.append(target)
    filelist = OUTPUT / 'kernel/link.filelist'
    filelist.write_bytes((PREVIOUS / 'build/fairlady/kernel/link.filelist').read_bytes())
    arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for target in archives:
        baseline = DEVICE / 'out/current/run107/build/fairlady' if target.parent.name == 'display' else PREVIOUS / 'build/fairlady'
        old = '-Wl,-force_load,' + str(baseline / target.relative_to(OUTPUT))
        assert arguments.count(old) == 1
        arguments[arguments.index(old)] = '-Wl,-force_load,' + str(target)
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if path not in archives:
                reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute():
            reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, SDK_OBJECTS)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = dict(before['source_sha256'])
    sources.update({str(path.relative_to(DEVICE)): digest(path) for folder in (OUTPUT, USER)
                    for path in folder.rglob('*') if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.py', '.S', '.inc', '.patch')})
    sources.update(frozen)
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
        changed_objects=[path.name for path in records], baseline_manifest='out/current/run193/analysis/source-build.json',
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
        lower_gpu_aperture_bytes=33554432, lower_gpu_table_pages=18, per_resource_gpu_stride_bytes=8388608,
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
        probe_overlay_cpu_copy_and_new_system_frame_gpu_scanout_trial_not_metal=True,
        physical_disk_write_enabled=False, renderer_enabled=False, hardware_tested=False,
        actual_system_frame_gpu_scanout_trial_enabled=True, no_cpu_pixel_copy_on_successful_gpu_frame=True,
        gpu_scanout_trial_frames=64, gpu_scanout_band_rows=256, early_retirement_disabled=True,
        gop_destination_only_registered_pe_video_mapping=True, unknown_dma_holds_original_swap_and_pins=True,
        bounded_owned_fence_panic_quiesce_preserves_original_renderer=True,
        hfi_sequence_preframe_budget_no_wrap_or_reset=True)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run194_pack'}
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
