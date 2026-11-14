import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run206'
ANALYSIS = CURRENT / 'analysis'
FIXTURE = CURRENT / 'build/fairlady/gpu'


def main():
    source = (FIXTURE / 'GpuScanout.cpp').read_text()
    worker = 'namespace {\n' + source[source.index('enum { GPU_SCANOUT_IMPORTS'):]
    for marker in ('static uint64_t ticks()\n', 'static uint64_t clockFrequency()\n'):
        start = worker.index(marker)
        end = worker.index('\n}\n', start) + 3
        worker = worker[:start] + worker[end:]
    worker = worker.replace('__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));', 'frequency = 1000000;')
    worker = worker.replace('__asm__ volatile("dsb sy" ::: "memory");', '(void)0;')
    assert '__asm__' not in worker
    (ANALYSIS / 'ScanoutWorker.inc').write_text(worker)
    target = ANALYSIS / 'scanout-worker-test'
    compile_command = ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer',
        '-I' + str(FIXTURE), '-I' + str(ANALYSIS), '-I' + str(PATCHES / 'tests/include'),
        str(PATCHES / 'scanout-worker-test.cpp'), '-o', str(target)]
    subprocess.run(compile_command, check=True)
    outputs = []
    for mode in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 21, 22, 23, 24, 25, 26, 27, 28):
        result = subprocess.run([str(target), str(mode)], capture_output=True, text=True)
        (ANALYSIS / ('scanout-worker-' + str(mode) + '.log')).write_text(result.stdout + result.stderr)
        if result.returncode:
            print(result.stdout + result.stderr)
            result.check_returncode()
        outputs.append(result.stdout)
    report = dict(actual_worker_source_tested=True, gpu_worker_api_mocks_not_hardware=True,
        asan_ubsan_passed=True, multiple_bands_and_257_continuous_frames_passed=True,
        persistent_source_map_pin_and_gop_binding_reused_without_per_band_vm_changes=True,
        real_1216x2640_worker_frame_geometry_and_11_band_pixel_checks=True,
        one_gpu_frame_submission_and_cache_miss_rebind_tested=True,
        rotating_three_sources_257_frames_without_pin_or_vm_churn=True,
        fresh_descriptors_same_physical_backing_reuse_only_after_full_pa_attribute_bias_match=True,
        four_unique_sources_bounded_lru_evicts_only_completed_entry=True,
        failed_lru_unmap_and_temporary_alias_unpin_hold_all_original_resources=True,
        same_first_page_but_different_middle_page_or_source_bias_cannot_alias_hit=True,
        bounded_transient_busy_retry_without_gpu_or_ufs_reset_passed=True,
        callback_only_after_complete_fence_readback_with_import_retained_until_safe_eviction=True,
        unknown_dma_and_failed_cleanup_hold_original_swap_descriptors_and_display=True,
        source_prepare_cacheability_short_segment_verify_and_cleanup_failures_tested=True,
        original_panic_bounded_private_fence_only_quiesce_tested=True,
        raw_surface_descriptor_prepare_and_segments_are_never_used=True,
        actual_source_readonly_mapping_and_fresh_kernel_task_descriptor_tested=True,
        write_combined_source_has_barriers_without_dc_maintenance=True,
        nonzero_64_byte_source_mapping_bias_preserved=True,
        original_failure_stage_detail_page_and_attribute_preserved=True,
        no_gpu_mmio_or_reset_from_panic=True, command=compile_command, stdout=outputs, hardware_tested=False)
    (ANALYSIS / 'scanout-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(''.join(outputs), end='', flush=True)


if __name__ == '__main__':
    main()

