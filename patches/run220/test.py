import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import xml.etree.ElementTree as ET


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run220'
ANALYSIS = CURRENT / 'analysis'
FIXTURE = CURRENT / 'build/fairlady/gpu'


def method(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    ending = opening + 1
    while depth:
        depth += (source[ending] == '{') - (source[ending] == '}')
        ending += 1
    return source[start:ending]


def run(name, arguments, cwd=None):
    result = subprocess.run(arguments, capture_output=True, text=True, timeout=180, cwd=cwd)
    (ANALYSIS / (name + '.log')).write_text(result.stdout + result.stderr)
    if result.returncode:
        print(result.stdout + result.stderr, flush=True)
        result.check_returncode()
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def cache_symbols():
    return runpy.run_path(str(PATCHES / 'audit-frameworks.py'))['main']()


def composition_reference_check():
    reference = DEVICE / 'out/current/run174/reference'
    hashes = {
        reference / 'a6xx.xml': '945bce5e449766ccfe81d70b1a37d8ecedb8f0c091eed9983b0b76acca958e2c',
        reference / 'a6xx_enums.xml': 'abc0759bca99bb523fa5a1d2eb02c9ffcdcb9c783887ae76376173ec3aa3d941',
        reference / 'adreno_pm4.xml': 'ff1e308f0900f93e2601393bfd5bd7a7a2ec1c606644952f826ff91e530c8b77',
        reference / 'tu_clear_blit.cc': '3d3286d3a25d9d7ad5ac754f711d2a689e56c577183e1f8355fc5afc219ec637',
    }
    for path, expected in hashes.items():
        assert hashlib.sha256(path.read_bytes()).hexdigest() == expected, path
    assert hashlib.sha256((DEVICE / 'patches/run199/reference/adreno_common.xml').read_bytes()).hexdigest() == 'f898e4eee3de5f92d25597f003e5550a24fe50552d25555d6916dcd1b922d6f6'
    common = ET.fromstring((DEVICE / 'patches/run199/reference/adreno_common.xml').read_bytes())
    factors = next(node for node in common.iter() if node.attrib.get('name') == 'adreno_rb_blend_factor')
    values = {node.attrib['name']: int(node.attrib['value'], 0) for node in factors}
    assert values['FACTOR_ONE'] == 1 and values['FACTOR_ONE_MINUS_SRC_ALPHA'] == 7
    nodes = list(ET.fromstring((reference / 'a6xx.xml').read_bytes()).iter())
    for name, offset in {'RB_A2D_PIXEL_CNTL': 0x8c01, 'TPL1_A2D_SRC_TEXTURE_INFO': 0xb2c0,
        'TPL1_A2D_SRC_TEXTURE_SIZE': 0xb2c1, 'TPL1_A2D_SRC_TEXTURE_BASE': 0xb2c2,
        'TPL1_A2D_SRC_TEXTURE_PITCH': 0xb2c4, 'GRAS_A2D_SRC_XMIN': 0x8501,
        'TPL1_A2D_WINDOW_OFFSET': 0xb2d1}.items():
        assert any(node.attrib.get('name') == name and int(node.attrib.get('offset', '-1'), 0) == offset for node in nodes)
    for name, low, high in [('COLOR_SRC_FACTOR', 6, 10), ('COLOR_DST_FACTOR', 14, 18),
        ('ALPHA_SRC_FACTOR', 19, 23), ('ALPHA_DST_FACTOR', 27, 31)]:
        assert any(node.attrib.get('name') == name and node.attrib.get('low') == str(low) and
                   node.attrib.get('high') == str(high) for node in nodes)
    enum_nodes = list(ET.fromstring((reference / 'a6xx_enums.xml').read_bytes()).iter())
    assert any(node.attrib.get('name') == 'FMT6_8_8_8_8_UNORM' and int(node.attrib.get('value', '-1'), 0) == 0x30 for node in enum_nodes)
    return dict(mesa_revision='dcc51bad2014f2ed48be75333cd9480f18e8e592',
        files={str(path.relative_to(DEVICE)): value for path, value in hashes.items()},
        blend_reference_sha256=hashlib.sha256((DEVICE / 'patches/run199/reference/adreno_common.xml').read_bytes()).hexdigest(),
        nativeadreno_myron_reference='5bbeb3b8d049a637a595090319835a49e58a8b56',
        texture_pitch_xy_format_blend_and_ifmt_checked=True)


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    upstream = json.loads((DEVICE / 'patches/run199/reference/upstream-revisions.json').read_text())
    for entry in upstream.values():
        assert hashlib.sha256((DEVICE / 'patches/run199' / entry['path']).read_bytes()).hexdigest() == entry['sha256']
    serial_reference_hashes = {
        'patches/run160/reference/adreno_hfi.h': 'e733c9bc147495d66aa0a855e363f80299f52840f817698956c87ebcc30e2a06',
        'patches/run160/reference/adreno_gen8_hwsched_hfi.c': '0f03247ec8d2739135c71a7fd017511b614f73c0210acfe7209dc04dcf380304',
        'out/reference/unixnu-oneplus13t-shad0w/Adreno830/A830Hfi.cpp': '633be436e70bf9dc227e73340c80f931ae69296e5edfa423d600bf5d55198967',
    }
    for name, expected in serial_reference_hashes.items():
        assert hashlib.sha256((DEVICE / name).read_bytes()).hexdigest() == expected, name
    assert 'FIELD_PREP(GENMASK(31, 20), seqnum)' in (DEVICE / 'patches/run160/reference/adreno_hfi.h').read_text()
    assert 'seq_=(seq_+1)&0xfffu;' in (DEVICE / 'out/reference/unixnu-oneplus13t-shad0w/Adreno830/A830Hfi.cpp').read_text()
    composition_reference = composition_reference_check()
    iokit = (CURRENT / 'build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()
    assert iokit.count('!fairladyGpuGrant && !native_sandbox_grant(service)') == 3
    assert iokit.count('fairlady_gpu_surface_observed(client, selector, ret);') == 3
    assert 'fairlady_gpu_surface_observed(userClient, args->index, result);' in iokit
    mach = (CURRENT / 'build/fairlady/xnu-source/osfmk/arm64/bsd_arm64.c').read_text()
    assert mach.count('!fairlady_gpu_surface_mach_gate((unsigned)call_number, &args)') == 1
    assert 'mac_task_mach_trap_evaluate(proc, call_number)' in mach
    assert '#include "GpuSurfaceAccess.h"' in iokit
    assert '!fairlady_gpu_client_grant(service, client)' in iokit
    assert 'disallowAccess = !IOTaskHasEntitlement(owningTask, requiredEntitlementString->getCStringNoCopy());' in iokit
    owned_source = (FIXTURE / 'GmuMemory.cpp').read_text()
    assert 'kIOMapAnywhere | kIOMapReadOnly | kIOMapInhibitCache' in owned_source
    assert 'mapping->getSize() != static_cast<IOBufferMemoryDescriptor *>(descriptor)->getLength()' in owned_source
    assert 'createMappingInTask(current_task(), 0,' in owned_source
    client_source = (FIXTURE / 'GpuUser.cpp').read_text()
    assert 'current_task() != ownerTask' in client_source and 'fairlady_gpu_probe_authorized()' in client_source
    assert 'sizeof(FgpuCpuMapping)' in client_source
    launch = (FIXTURE / 'GpuProbeLaunch.c').read_text()
    expected_launch = (DEVICE / 'patches/run200/GpuProbeLaunch.c').read_text()
    for marker in ('static int parseReport(', 'static int sameDataFile(', 'int fairlady_gpu_probe_authorized('):
        assert method(launch, marker) == method(expected_launch, marker)
    access_source = (ANALYSIS / 'access-test.cpp')
    access_source.write_text((PATCHES / 'access-test.cpp').read_text().replace('@PARSER@', method(launch, 'static int parseReport(')))
    access_target = ANALYSIS / 'access-test'
    access_compile = ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(FIXTURE),
        str(access_source), '-o', str(access_target)]
    run('access-host-compile', access_compile)
    access = run('access-host', [str(access_target)])
    print(access['stdout'], end='', flush=True)
    hud_source = ANALYSIS / 'user-hud-test.cpp'
    hud_source.write_text((PATCHES / 'hud-test.cpp').read_text().replace('@FORMAT@',
        method((FIXTURE / 'GpuStart.cpp').read_text(), 'static void formatGpuUser(')))
    hud_target = ANALYSIS / 'user-hud-test'
    run('user-hud-compile', ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(FIXTURE),
        '-I' + str(PATCHES / 'tests/include'), str(hud_source), '-o', str(hud_target)])
    hud_result = run('user-hud', [str(hud_target)])
    print(hud_result['stdout'], end='', flush=True)
    runpy.run_path(str(PATCHES / 'test-console.py'))['main']()
    present_target = ANALYSIS / 'present-test'
    run('present-host-compile', ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(FIXTURE),
        str(PATCHES / 'present-test.cpp'), '-o', str(present_target)])
    present_process = subprocess.run([str(present_target)], cwd=ANALYSIS, capture_output=True, text=True, check=True)
    (ANALYSIS / 'present-host.log').write_text(present_process.stdout + present_process.stderr)
    print(present_process.stdout, end='', flush=True)
    present_console = ANALYSIS / 'present-console.o'
    (ANALYSIS / 'present-fixture.c').write_text((ANALYSIS / 'panic-fixture/panic-first.c').read_text().replace(
        'int main(void)', 'int original_panic_test_main(void)').replace(
        '#include "console.c"', '#include "' + str(ANALYSIS / 'panic-fixture/console.c') + '"'))
    run('present-console-compile', ['/usr/bin/clang', '-std=gnu17', '-g',
        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I' + str(ANALYSIS),
        '-I' + str(DEVICE / 'drivers/BootProgress'),
        '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver')] +
        ['-DXNU_FAIRLADY_' + name + '=1' for name in ('SCANOUT_HUD', 'GPU_PROBE', 'MATCHED_21H461', 'EARLY_HUD', 'UI_ROLE_PROBE',
            'LSD_TRACE', 'LSD_ACTIVITY', 'LSD_LONGRUN', 'UI_DISPLAY_CHAIN', 'SWAP_PATH')] +
        ['-c', str(PATCHES / 'present-console.c'), '-o', str(present_console)])
    console_target = ANALYSIS / 'present-console-test'
    run('present-console-link', ['/usr/bin/clang++', '-std=c++17', '-g', '-fsanitize=address,undefined',
        '-fno-sanitize-recover=all', '-I' + str(FIXTURE), '-I' + str(PATCHES / 'tests/include'),
        str(present_console), str(FIXTURE / 'GpuPresent.cpp'), '-o', str(console_target)])
    console_result = run('present-console-host', [str(console_target)])
    print(console_result['stdout'], end='', flush=True)
    ufs = CURRENT / 'build/fairlady/native-ufs/source'
    original_commands = (DEVICE / 'out/current/run160/build/fairlady/native-ufs/source/RootCommands.h').read_text()
    expected_commands = original_commands.replace('static IOReturn hostRead4k (',
        'static constexpr uint32_t kUfsReadTimeoutUs = 30000000;\n\nstatic IOReturn hostRead4k (').replace(
        'blocks * 4096U, 1000000, &scsi)', 'blocks * 4096U, kUfsReadTimeoutUs, &scsi)')
    assert (ufs / 'RootCommands.h').read_text().rstrip() == expected_commands.rstrip()
    ufs_target = ANALYSIS / 'ufs-command-test'
    run('ufs-host-compile', ['/usr/bin/clang++', '-std=c++17', '-O1', '-g',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer',
        '-I' + str(ufs), str(PATCHES / 'ufs-tests/RootCommands.cpp'), '-o', str(ufs_target)])
    ufs_result = run('ufs-host', [str(ufs_target)])
    print(ufs_result['stdout'], end='', flush=True)
    implementation = (FIXTURE / 'GmuBoot.cpp').read_text()
    memory = (FIXTURE / 'GmuMemory.cpp').read_text()
    (ANALYSIS / 'SubmitPort.inc').write_text('\n'.join(method(implementation, marker) for marker in
        ('bool gpuCommand(', 'bool gpuIdle()', 'void captureGpu(')) + '\n')
    (ANALYSIS / 'SubmitApi.inc').write_text('\n'.join(method(implementation, marker) for marker in
        ('IOReturn FairladyGpuSubmitNext(', 'IOReturn FairladyGpuBlitNext(', 'IOReturn FairladyGpuVmTest(')) + '\n')
    start = implementation.index('namespace {\nstatic FairladyGpuExecReport userExecution;')
    (ANALYSIS / 'UserApi.inc').write_text(implementation[start:])
    (ANALYSIS / 'MemoryVmPort.inc').write_text(method(memory, 'static bool vmOwnedRoute(') + '\n' + method(memory, 'struct VmPort {') + ';\n')
    (ANALYSIS / 'MemoryBoApi.inc').write_text(memory[memory.index('uint32_t FairladyGpuBoAllocate('):memory.index('bool FairladyGpuCommandArena(')])
    imported = (FIXTURE / 'GpuTaskImport.cpp').read_text()
    (ANALYSIS / 'TaskImportApi.inc').write_text(imported[imported.index('bool FairladyGpuTaskImportSync('):])
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    cpp = ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(FIXTURE), '-I' + str(FIXTURE / 'arm-smmu'), '-I' + str(ANALYSIS), '-I' + str(PATCHES),
        '-I' + str(PATCHES / 'tests/include'), '-I' + str(DEVICE / 'patches/run162/tests/include')]
    objects = []
    for name, source in [('AdrenoPM4', FIXTURE / 'AdrenoPM4.c')] + [
            (name, FIXTURE / 'arm-smmu' / (name + '.c')) for name in
            ('ArmSmmu4K', 'ArmSmmu4KContext', 'ArmSmmu4KProgram', 'ArmSmmu4KLive', 'ArmSmmu4KAudit')]:
        target = ANALYSIS / (name + '.o')
        run(name + '-host-compile', ['/usr/bin/clang', '-std=c11'] + flags +
            ['-I' + str(FIXTURE / 'arm-smmu'), '-c', str(source), '-o', str(target)])
        objects.append(str(target))
    vm_source = (DEVICE / 'patches/run180/vm-test.cpp').read_text()
    marker = '    reset();\n    assert(!gpuVmAllocate'
    assert marker in vm_source
    vm_source = vm_source.replace(marker, '''    handle = reset();
    auto *imported = gpuVmFind(gpuVm, handle);
    for (unsigned index = 0; index < 4; index++) imported->external[index] = 0x800000 + index * 8192;
    VmPort surfacePort;
    assert(!gpuVmChange(surfacePort, gpuVm, handle, true));
    assert(gpuVm.live.tables.leaf_pages == 5 && gpuVmAudit(gpuVm));
    for (unsigned index = 0; index < 4; index++)
        assert((lowerStorage[1024 + index] & UINT64_C(0x0000fffffffff000)) == imported->external[index]);
    assert((lowerStorage[1028] & UINT64_C(0x0000fffffffff000)) == gpuVm.physical + 8192);
    assert(!gpuVmChange(surfacePort, gpuVm, handle, false) && gpuVmAudit(gpuVm));
    assert(synchronize[0] == 2 && synchronize[1] == 2 && gpuVmFree(gpuVm, handle));
''' + marker)
    vm_source = vm_source.replace('lowerStorage[1536]', 'lowerStorage[gpuVmTablePages * 512]').replace(
        '0x200000, 512}, gpuVmAddress, 2 * 1024 * 1024', '0x200000, gpuVmLeafBudget}, gpuVmAddress, gpuVmBytes').replace(
        'lowerStorage, 3,', 'lowerStorage, gpuVmTablePages,')
    vm_source = vm_source.replace('assert(page == lowerStorage + 1024 && bytes == 4096);',
        'assert(page >= lowerStorage + 1024 && page < lowerStorage + gpuVmTablePages * 512 && bytes == 4096);')
    vm_source = vm_source.replace('int main()\n{', '#include "multivm-tests.inc"\n#include "native-tests.inc"\n\nint main()\n{\n    testNativeVm(); testNativeSnapshots();\n    testResidentVm();')
    assert '    testResidentVm();' in vm_source
    vm_file = ANALYSIS / 'vm-test.cpp'
    vm_file.write_text(vm_source)
    vm_target = ANALYSIS / 'vm-test'
    run('vm-host-compile', cpp + [str(vm_file)] + objects + ['-o', str(vm_target)])
    vm_result = run('vm-host', [str(vm_target)])
    print(vm_result['stdout'], end='', flush=True)
    probe = ANALYSIS / 'gpu-probe-host.o'
    run('probe-host-compile', ['/usr/bin/clang', '-std=c11'] + flags + ['-Dmain=fgpu_probe_main',
        '-Dopen=probe_open', '-Dwrite=probe_write', '-Dclose=probe_close', '-Dusleep=probe_usleep',
        '-I' + str(PATCHES), '-c', str(PATCHES / 'gpu-probe.c'), '-o', str(probe)])
    stub = ANALYSIS / 'crash-stub.c'
    stub.write_text('void fairlady_install_crash_handler(void) { }\nvolatile unsigned fgpuStage;\n'
        'int memorystatus_control(unsigned command, int pid, unsigned flags, void *buffer, unsigned long size)\n'
        '{ (void)command; (void)pid; (void)flags; (void)buffer; (void)size; return 0; }\n'
        'int getpid(void) { return 42; }\n')
    stub_object = ANALYSIS / 'crash-stub.o'
    run('crash-stub-compile', ['/usr/bin/clang', '-std=c11', '-c', str(stub), '-o', str(stub_object)])
    target = ANALYSIS / 'submit-test'
    run('submit-host-compile', cpp + [str(PATCHES / 'submit-test.cpp'), str(FIXTURE / 'GpuPresent.cpp')] + objects +
        [str(probe), str(stub_object), '-o', str(target)])
    result = run('submit-host', [str(target)], cwd=ANALYSIS)
    print(result['stdout'], end='', flush=True)
    runpy.run_path(str(PATCHES / 'test-scanout.py'))['main']()
    frameworks = cache_symbols()
    report = dict(native_vm_128_objects_and_dual_cb_faults_tested=True,
        native_nested_snapshot_protected_opcode_and_cycle_bounds_tested=True,
        metal_runtime_not_executed_by_host_fgpu_mock=True, asan_ubsan_passed=True, actual_source_import_cache_fill_user_core_tested=True,
        actual_userspace_probe_host_passed=True, original_bo_regressions_passed=True,
        actual_vm_port_and_dual_context_tests_passed=True, noncontiguous_surface_pages_and_private_fence_tested=True,
        separate_cpu_device_cache_views_tested=True, eight_surface_fault_modes_retain_pinned_resources=True,
        cached_framework_symbols_qualified=frameworks, actual_apple_framework_executed_on_host=False,
        expected_total_fills=16, expected_total_reads=16, expected_surface_imports=2, expected_surface_fills=8,
        expected_direct_surface_pixel_checks=8192, expected_direct_surface_guard_checks=24576,
        expected_presented_gpu_snapshots=24, cpu_copy_presentation_is_not_zero_copy_or_system_composition=True,
        expected_indirect_fetches=20, expected_canonical_user_words=45, expected_indirect_words=36,
        expected_raw_envelope_words=[15, 19, 23, 27],
        immutable_command_resources_created_reused_and_destroyed=10,
        expected_batch_sizes=[1, 2, 3, 4, 4, 3, 2, 1],
        disjoint_complete_pixel_partitions_and_all_intermediate_ibs_checked=True,
        immutable_upload_source_overwritten_before_reuse=True,
        command_pool_capacity_generation_close_and_range_regressions_passed=True,
        batch_missing_contribution_nonreturn_and_corruption_keep_dma_resources=True,
        failed_wait_cannot_retire_command_references=True,
        persistent_gpu_command_arena_published_once_and_fetched_without_staging=True,
        command_gpu_page_exact_original_allocation_bounds_tested=True,
        persistent_page_body_padding_free_slots_and_corrupted_wait_audited=True,
        persistent_storage_cross_session_isolation_generation_and_zero_on_free_tested=True,
        gpu_commands_published=36, persistent_command_ibs=54, gpu_commands_freed=36,
        total_resources_created_and_freed=7, gpu_composition_frames_and_waits=4, gpu_composition_ibs=10,
        source_iosurfaces_committed=2, actual_texture_reads_and_premultiplied_alpha_layers_tested=True,
        nonuniform_source_pixels_crop_offsets_pitch_and_alpha_0_128_255_tested=True,
        composition_wire_rejections_ownership_source_lifetime_and_close_order_tested=True,
        independent_float_register_interpreter_compared_with_integer_reference=True,
        source_and_output_guards_hashes_private_fence_and_failed_wait_retention_tested=True,
        composition_missing_fetch_layer_fence_ack_and_corrupt_command_retain_all_dma=True,
        composition_reference=composition_reference,
        layout_resources_created_and_freed=4, typed_render_programs_created_and_freed=8,
        typed_render_frames_and_waits=12, typed_render_indirect_fetches=24,
        resource_layouts=[dict(kind='bo', width=1024, height=256, row_bytes=4096, offset=0, bytes=1052672),
                         dict(kind='bo', width=512, height=512, row_bytes=2112, offset=256, bytes=1089536),
                         dict(kind='iosurface', width=512, height=384, row_bytes=2048, offset=0, bytes=790528),
                         dict(kind='iosurface', width=720, height=1280, row_bytes=2944, offset=0, bytes=3772416)],
        typed_interface_layout_query_program_render_wait_read_present_free_exercised=True,
        true_2d_pitch_xy_and_offset_packets_verified_against_a8xx_xml=True,
        new_frames_change_both_halves_and_reuse_first_program_after_second=True,
        layout_width_height_pitch_offset_size_format_overflow_negative_tests_passed=True,
        rectangle_overlap_gap_and_unused_fields_rejected=True,
        maximum_1025_noncontiguous_pages_and_private_fence_mapped_audited=True,
        first_middle_and_last_import_page_failures_retire_pins=True,
        resource_unknown_dma_and_failed_wait_preserve_program_bo_pin_and_mapping=True,
        full_resource_pixels_row_padding_prefix_trailing_guard_and_fence_checked=True,
        four_simultaneously_resident_resources_and_stable_independent_gpu_addresses_tested=True,
        actual_vmport_multitable_publication_and_full_64mib_pte_audit_tested=True,
        all_resident_peer_pixels_and_padding_and_guards_verified_after_each_render=True,
        owned_dynamic_bo_allocate_prepare_attribute_map_and_failed_complete_tested=True,
        cpu_map_owner_handle_lifetime_and_close_cleanup_tested=True,
        production_readonly_uncached_mapping_flags_source_checked=True,
        maximum_surface_full_ipc_read_cache_work_linear_and_late_damage_detected=True,
        parent_stream_only_thread_sync_and_final_device_fence=True,
        old_five_word_envelope_and_nested_thread_control_rejected=True,
        no_ib_return_prevents_parent_fence_and_keeps_busy_resources=True,
        actual_idle_reason_branches_and_ao_snapshots_tested=True,
        actual_failure_formatter_fits_80_column_hud_and_bounds_tested=True,
        canonical_user_pm4_all_words_and_zero_tail_negative_tests_passed=True,
        current_owned_fence_required_before_read_present_reuse_or_free=True,
        duplicate_wait_idempotent_and_cross_session_fence_rejected=True,
        indirect_missing_fetch_and_staging_corruption_retain_dma_resources=True,
        synchronous_submit_and_completion_validation_not_general_async_queue=True,
        transaction_bounds_guards_scanout_repaint_and_panic_priority_tested=True,
        actual_console_and_backend_early_and_post_scanout_presentation_tested=True,
        exact_surface_access_negative_tests_passed=True, actual_ior_return_and_creation_failure_cases=11,
        mach100_gate_owned_port_and_lock_unlock_only_tested=True,
        ufs_delayed_completion_passes_after_old_deadline=True, ufs_absolute_30_second_timeout_and_quarantine_preserved=True,
        actual_target_hardware_qualified=False, hardware_tested=False, access=access, vm=vm_result, submit=result,
        hfi_serial_protocol_reference_sha256=serial_reference_hashes,
        upstream_performance_reference_pinned=upstream,
        hfi_wire_zero_wrap_and_full_echo_ack_with_monotonic_host_total_tested=True,
        queue_drain_backpressure_and_stale_ack_refusal_before_enable_tested=True,
        actual_display_fences_cross_16bit_boundary_and_no_presubmit_generation_wrap=True,
        scanout_whole_frame_one_ib_one_fence_actual_pm4_tested=True,
        scanout_persistent_frame_program_and_no_vm_churn_on_reuse_tested=True,
        scanout_full_64mib_four_reservation_16384_leaves_and_ro_permissions_tested=True,
        scanout_failed_frame_retains_references_private_fences_and_commands=True,
        tested_source_sha256={str(path.relative_to(DEVICE)): hashlib.sha256(path.read_bytes()).hexdigest()
                             for folder in (FIXTURE, PATCHES) for path in folder.rglob('*')
                             if path.is_file() and path.suffix in ('.c', '.cpp', '.h', '.inc', '.py', '.mm')})
    (ANALYSIS / 'surface-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('IOSurface import host regression and original 21H461 framework-symbol audit passed', flush=True)


if __name__ == '__main__':
    main()
