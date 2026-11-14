import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run180'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
PREVIOUS = DEVICE / 'out/current/run179'
BOOT = DEVICE / 'artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img'
USER = CURRENT / 'user'
SDK_OBJECTS = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def command(name, arguments, cwd=DEVICE):
    (ANALYSIS / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


def main():
    if BOOT.exists() or (OUTPUT / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite Run180 release')
    runpy.run_path(str(PATCHES / 'build-user.py'))['main']()
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    os.environ['TMPDIR'] = str(CURRENT)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    frozen = {str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
              if path.is_file() and path.suffix in ('.py', '.cpp', '.c', '.h', '.inc', '.patch')}
    freeze = ANALYSIS / 'source-freeze.json'
    if freeze.exists():
        assert json.loads(freeze.read_text()) == frozen
    else:
        with freeze.open('x') as stream:
            stream.write(json.dumps(frozen, indent=2) + '\n')
    (OUTPUT / 'kernel').mkdir(parents=True, exist_ok=True)
    BOOT.parent.mkdir(parents=True, exist_ok=True)
    tests = json.loads((ANALYSIS / 'cp-tests.json').read_text())
    assert tests['asan_ubsan_passed'] and tests['submitted_distinct_slots'] == 8 and tests['offscreen_rounds'] == 4
    assert tests['firmware_raw_limit']['max_hfi_words'] == 32 and tests['raw_chunks_words'] == [30, 17]
    for name, expected in tests['tested_source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    assert tests['vm_asan_ubsan_passed'] and tests['actual_user_probe_host_passed']
    assert tests['panic_canvas_host_passed'] and tests['explicit_adhoc_signature_verified']
    assert tests['actual_amfi_arm64_passed'] and tests['readonly_cached_path_alias_tested']
    before = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    assert digest(PREVIOUS / 'build/fairlady/kernel/kernel.macho') == before['source_kernel_sha256']
    assert digest(DEVICE / 'artifacts/current/run179/UniXNU-fairlady-run179-user-2d-boot.img') == 'f0f8d87266fbf963096dec9c9247555e017cf7937745341c49d191d41f809ee6'
    for filename, expected in before['source_sha256'].items():
        assert digest(DEVICE / filename) == expected, filename
    for folder in ('adt', 'owner-policy', 'data', 'initial-var', 'boot-progress', 'gpu'):
        shutil.copytree(PREVIOUS / 'build/fairlady' / folder, OUTPUT / folder, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for folder, patch in (('boot-progress', 'console-banner.patch'),):
        command(patch, ['git', 'apply', '--directory=' + str((OUTPUT / folder).relative_to(DEVICE)), str(PATCHES / patch)])
    exec_source = DEVICE / 'out/current/run105/build/fairlady/xnu-source/bsd/kern/kern_exec.c'
    assert digest(exec_source) == '46d23e47b96ada4bccd53748244101d19bad01149ca567ffcc2cededf5a8621b'
    current_exec = OUTPUT / 'xnu-source/bsd/kern/kern_exec.c'
    current_exec.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(exec_source, current_exec)
    command('kern-exec-patch', ['git', 'apply', '--directory=' + str((OUTPUT / 'xnu-source').relative_to(DEVICE)), str(PATCHES / 'kern-exec.patch')])
    for source in PATCHES.rglob('*'):
        if source.suffix in ('.h', '.cpp', '.c') and not source.name.endswith('-test.cpp'):
            if source.name == 'build-image.py': continue
            destination = OUTPUT / 'gpu' / source.relative_to(PATCHES)
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, destination)
    shutil.copy2(PATCHES / 'build-image.py', OUTPUT / 'adt/build-image.py')
    for filename in ('GpuZap.o',):
        shutil.copy2(PREVIOUS / 'build/fairlady/gpu' / filename, OUTPUT / 'gpu' / filename)
    for name, filename, language, subsystem in (
            ('gmu-memory', 'gpu/GmuMemory.cpp', '-xc++', 'iokit'),
            ('secure-memory', 'gpu/GpuSecureMemory.cpp', '-xc++', 'iokit'),
            ('gmu-boot', 'gpu/GmuBoot.cpp', '-xc++', 'iokit'),
            ('gpu-start', 'gpu/GpuStart.cpp', '-xc++', 'iokit'),
            ('gpu-user', 'gpu/GpuUser.cpp', '-xc++', 'iokit'),
            ('ram-block', 'gpu/NativeRamBlock.cpp', '-xc++', 'iokit'),
            ('console', 'boot-progress/BootProgress.c', '-xc', 'osfmk')):
        recipe_name = 'gmu-memory' if name in ('gpu-user', 'ram-block') else name
        recipe = next(DEVICE / 'out/current' / tag / 'analysis' / (recipe_name + '-compile-command.json')
                      for tag in ('run177', 'run169', 'run166', 'run165', 'run164', 'run160')
                      if (DEVICE / 'out/current' / tag / 'analysis' / (recipe_name + '-compile-command.json')).exists())
        arguments = json.loads(recipe.read_text())
        source = OUTPUT / filename
        arguments[arguments.index(language) + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(source.with_suffix('.o'))
        for index, argument in enumerate(arguments):
            if index and arguments[index - 1] == '-include' and Path(argument).name == 'GmuMemoryAccess.h':
                arguments[index] = str(OUTPUT / 'gpu/GmuMemoryAccess.h')
        arguments[1:1] = ['-I' + str(USER), '-I' + str(DEVICE / 'out/build-support/xnu-sdk/drivers/RamBlock'), '-I' + str(DEVICE / 'out/build-support/xnu-sdk/build/storage-abi/include'), '-I' + str(OUTPUT / 'gpu'), '-I' + str(OUTPUT / 'boot-progress')]
        dependency = ANALYSIS / (name + '-dependencies.d')
        arguments += ['-MMD', '-MF', str(dependency)]
        command(name + '-compile', arguments, SDK_OBJECTS / subsystem / 'DEVELOPMENT')
        dependencies = dependency.read_text().replace('\\\n', ' ').split()[1:]
        for dependency_name in dependencies:
            if '/build/fairlady/gpu/' in dependency_name:
                assert str(OUTPUT / 'gpu') + '/' in dependency_name, dependency_name
    smmu_objects = []
    for name in ('ArmSmmu4KLive', 'ArmSmmu4KProgram', 'ArmSmmu4KAudit'):
        source = OUTPUT / 'gpu/arm-smmu' / (name + '.c')
        target = OUTPUT / 'gpu' / (name + '.o')
        recipe = json.loads((ANALYSIS / 'gmu-memory-compile-command.json').read_text())
        recipe[recipe.index('-xc++')] = '-xc'
        recipe[recipe.index('-xc') + 1] = str(source)
        recipe[recipe.index('-o') + 1] = str(target)
        for index in range(len(recipe) - 2, -1, -1):
            if recipe[index] == '-include' and Path(recipe[index + 1]).name == 'GmuMemoryAccess.h':
                del recipe[index:index + 2]
        for option in ('--driver-mode=g++', '-std=gnu++2b', '-fsized-deallocation', '-fapple-kext',
                       '-fc++-static-destructors=none'):
            if option in recipe: recipe.remove(option)
        for index, argument in enumerate(recipe[:-1]):
            if argument == '-MF': recipe[index + 1] = str(ANALYSIS / (name + '-dependencies.d'))
        recipe += ['-std=gnu11']
        command(name + '-compile', recipe, SDK_OBJECTS / 'iokit/DEVELOPMENT')
        smmu_objects.append(name + '.o')
    for name, source, target in (
            ('gpu-probe-launch', OUTPUT / 'gpu/GpuProbeLaunch.c', OUTPUT / 'gpu/GpuProbeLaunch.o'),
            ('kern-exec', current_exec, OUTPUT / 'kernel/kern_exec.o')):
        arguments = json.loads((DEVICE / 'out/current/run105/analysis/kern-exec-compile-command.json').read_text())
        arguments[arguments.index('-xc') + 1] = str(source)
        arguments[arguments.index('-o') + 1] = str(target)
        arguments[1:1] = ['-I' + str(USER), '-I' + str(OUTPUT / 'gpu'), '-I' + str(OUTPUT / 'initial-var'), '-I' + str(OUTPUT / 'boot-progress')]
        arguments += ['-MMD', '-MF', str(ANALYSIS / (name + '-dependencies.d'))]
        command(name + '-compile', arguments, SDK_OBJECTS / 'bsd/DEVELOPMENT')
    for folder, archive, objects in (
            ('gpu', 'libFairladyGpu.a', tuple(['GmuMemory.o', 'GmuBoot.o', 'GpuStart.o', 'GpuSecureMemory.o', 'GpuUser.o', 'GpuProbeLaunch.o'] + smmu_objects)),
            ('boot-progress', 'libBootProgress.a', ('BootProgress.o',))):
        target = OUTPUT / folder / archive
        shutil.copy2(PREVIOUS / 'build/fairlady' / folder / archive, target)
        command(folder + '-archive', ['xcrun', 'ar', 'rcs', str(target)] + [str(OUTPUT / folder / name) for name in objects])
    ram_archive = OUTPUT / 'gpu/libRamBlock.a'
    shutil.copy2(DEVICE / 'out/build-support/xnu-sdk/build/ram-block/libRamBlock.a', ram_archive)
    command('ram-block-archive', ['xcrun', 'ar', 'rcs', str(ram_archive), str(OUTPUT / 'gpu/NativeRamBlock.o')])
    filelist = OUTPUT / 'kernel/link.filelist'
    old_exec = str(PREVIOUS / 'build/fairlady/kernel/kern_exec.o')
    link_text = (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text()
    assert link_text.splitlines().count(old_exec) == 1
    filelist.write_text(link_text.replace(old_exec, str(OUTPUT / 'kernel/kern_exec.o')))
    arguments = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    arguments[arguments.index('-filelist') + 1] = str(filelist)
    arguments[arguments.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    for folder, archive in (('gpu', 'libFairladyGpu.a'), ('boot-progress', 'libBootProgress.a')):
        old = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady' / folder / archive)
        assert arguments.count(old) == 1
        arguments[arguments.index(old)] = '-Wl,-force_load,' + str(OUTPUT / folder / archive)
    old_ram = '-Wl,-force_load,' + str(PREVIOUS / 'build/fairlady/gpu/libRamBlock.a')
    assert arguments.count(old_ram) == 1
    arguments[arguments.index(old_ram)] = '-Wl,-force_load,' + str(ram_archive)
    reused = set(filelist.read_text().splitlines())
    for argument in arguments:
        if argument.startswith('-Wl,-force_load,'):
            path = Path(argument.split('-Wl,-force_load,', 1)[1])
            if OUTPUT not in path.parents:
                reused.add(str(path))
        elif argument.endswith(('.o', '.a')) and Path(argument).is_absolute():
            reused.add(argument)
    hashes = {name: digest(Path(name)) for name in sorted(reused)}
    command('kernel-link', arguments, SDK_OBJECTS)
    assert hashes == {name: digest(Path(name)) for name in hashes}
    sources = {path for folder in (OUTPUT, PATCHES, USER, DEVICE / 'patches/run163', DEVICE / 'patches/run162', DEVICE / 'patches/run161') for path in folder.rglob('*')
               if path.is_file() and '__pycache__' not in path.parts and path.suffix in ('.c', '.cpp', '.h', '.py', '.S', '.inc', '.patch')}
    report = dict(full_source_kernel_relink=True, binary_patching=False, build='21H461',
        changed_objects=['BootProgress.o', 'GmuMemory.o', 'GmuBoot.o', 'GpuStart.o', 'GpuSecureMemory.o', 'GpuUser.o', 'NativeRamBlock.o', 'GpuProbeLaunch.o', 'kern_exec.o'] + smmu_objects,
        cached_launchd_dump_panic_one_shot_route=True, owner_probe_cdhash_pinned=True,
        owner_probe_launch_type_none_only=True, normal_mac_launch_constraints_still_called=True,
        ram_report_readonly_same_data_mount=True,
        cached_exec_path_preserved_by_readonly_union=True, owner_probe_full_sha256_before_exec=True,
        original_static_entries_in_slot0=True, original_system_module_in_slot1=True,
        owner_probe_explicit_adhoc_no_cms=True, exec_first_failure_stage_latched=True,
        panic_capture_cursor_and_clear_preserved=True, panic_footer_fixed_position=True,
        smmu_store_source_register_never_r31=True, smmu_store_values_and_barriers_unchanged=True,
        smmu_all_owned_streams_shareability_nsh=True, lpac_fetch_sid1_bank1=True,
        lpac_data_and_instruction_translation_required=True, lpac_execution_queue_enabled=False,
        lpac_shares_immutable_gpu_tables_not_protected_csw=True,
        cpu_live_par_identity_and_uncached_gate=True, cpu_par_interrupts_and_prior_result_preserved=True,
        cpu_boot_graph_checked_before_sid0_activation=True, secure_sid2_read_translations_required=319,
        secure_probe_preserves_existing_route=True, secure_probe_does_not_read_protected_data_on_cpu=True,
        secure_probe_restores_tbu=True, secure_probe_is_not_secure_dma_proof=True,
        current_gpu_headers_precede_legacy_paths=True, actual_compile_dependencies_no_historical_gpu_headers=True,
        raw_notification_dmb_only=True, hfi_nc_shared_fences_dmb=True,
        notification_checkpoint_defers_framebuffer_repaint=True, raw_wait_probes_sid0_sid2_sid5=True,
        raw_pending_failure_never_resets_cm3=True, memory_policy_and_permissions_unchanged=True,
        gpu_globals_in_ttbr1=True, gpu_wire_address_bits=49, gpu_global_base=0x1ff8000000000,
        gpu_lower_empty_root=False, gpu_lower_live_topology=True, gpu_vm_pool_bytes=65536, gpu_vm_aperture=0x40000000, gpu_vm_aperture_bytes=2097152, gpu_vm_ab_remap_rounds=8, gpu_vm_both_contexts_invalidated=True, gpu_vm_quarantine_on_uncertainty=True, gpu_no_low_global_aliases=True,
        gpu_virtual_alignment_independent_of_physical_arena_offset=True,
        gpu_input_bits_limit=39, gpu_and_secure_geometry_shared=True, gmu_input_bits=32,
        baseline_manifest='out/current/run179/analysis/source-build.json', baseline_manifest_sha256=digest(PREVIOUS / 'analysis/source-build.json'),
        reused_gpu_archive_sha256=digest(PREVIOUS / 'build/fairlady/gpu/libFairladyGpu.a'),
        gpu_secure_metadata_bridge_enabled=True, gpu_secure_ownership_calls_enabled=True,
        gpu_secure_data_bytes=0x13f000, gpu_secure_data_owner='CP_PIXEL RW',
        gpu_secure_table_owners=['HLOS RW', 'CP_PIXEL RO'], gpu_secure_sid=2,
        gpu_secure_bank_selection='unused bank >=2 and no existing SID2 match',
        gpu_secure_domain_activation_enabled=True, gpu_secure_fsr_fault_mask='0xc00001fe',
        raw_async_cm3_fault_detection=True, raw_queue_wait_bounded=True, first_fault_immediate_immutable_publication=True,
        gpu_secure_preflight_only=False, gpu_gmu_start_enabled=True, gpu_hfi_start_enabled=True,
        gpu_hwsched_enabled=True, gpu_aqe_enabled=True, gpu_secure_csw_gpu_address=0xf0000000,
        gpu_trusted_base=0xf0000000, gpu_trusted_bytes=0x10000000,
        gpu_trusted_window_unchanged=True, gpu_trusted_readback_before_raw=True,
        gpu_sqe_write_enabled=True, gpu_sqe_control_cpu_write_enabled=False, gpu_cp_start_enabled=True,
        gpu_hfi_raw_commands_enabled=True, gpu_ap_ring_enabled=False, gpu_acceleration_enabled=False, bounded_userspace_2d_enabled=True, custom_gpu_abi='FairladyGpu2D v1', native_adreno_turnip_abi_enabled=False,
        serial_owned_submission_enabled=True, serial_submission_count=8,
        serial_submission_uses_existing_fence_page=True, no_cpu_completion_writes=True,
        serial_submission_single_flight=True, serial_submission_bounded_waits=True,
        serial_submission_post_completion_ledger_checks=True, new_gpu_mapping_enabled=True,
        userland_gpu_command_interface_enabled=True, arbitrary_user_pm4_enabled=False, user_bo_cpu_mapping_enabled=False, user_bo_readback_enabled=True, ram_addon_launch_enabled=True, original_apple_trust_modules_unchanged=True, renderer_enabled=False,
        raw_hfi_max_words=32, blit_raw_chunks_words=[30, 17],
        offscreen_2d_probe_enabled=True, offscreen_2d_rounds=4, offscreen_2d_ccu=0xced00ff0,
        offscreen_uses_preexisting_unused_ap_buffers=True, no_cpu_target_pixel_writes=True,
        gpu_zap_authentication_enabled=True, gpu_zap_metadata_bridge_registered=False,
        gpu_zap_metadata_noncacheable=True, gpu_signatures_bypassed=False,
        gpu_secure_hfi_request_enabled=True, physical_disk_write_enabled=False,
        cm3_held_in_reset=False, cpu_framebuffer_unchanged=True, touch_unchanged=True,
        owned_memory_bytes=4 * 1024**3, ram_data_bytes=1024**3, initial_var_entries=208, hud_rows=6,
        source_kernel_sha256=digest(OUTPUT / 'kernel/kernel.macho'),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in sorted(sources)}, hardware_tested=False)
    (ANALYSIS / 'source-build.json').write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'reused-link-inputs.json').write_text(json.dumps(hashes, indent=2) + '\n')
    namespace = {'__file__': str(DEVICE / 'patches/run92/build-image.py'), '__name__': 'run180_pack'}
    packer = OUTPUT / 'adt/build-image.py'
    exec(compile(packer.read_text(), str(packer), 'exec'), namespace)
    namespace['TRUST'] = USER / 'owner-trust.bundle'
    namespace['TRUST_SHA256'] = digest(USER / 'owner-trust.bundle')
    identity = runpy.run_path(str(DEVICE / 'patches/run104/build.py'))['IDENTITY']
    namespace['main'](OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT,
        prelink_directory=CURRENT / 'prelink', image_directory=CURRENT / 'image',
        owned_memory_bytes=4 * 1024**3, data_bytes=1024**3, packed_ramdisk=True, platform_identity=identity)
    for name, expected in report['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    for name, expected in frozen.items():
        assert digest(DEVICE / name) == expected, name
    BOOT.with_name(BOOT.name + '.sha256').write_text(digest(BOOT) + '  ' + BOOT.name + '\n')
    print(str(BOOT), flush=True)


if __name__ == '__main__':
    main()
