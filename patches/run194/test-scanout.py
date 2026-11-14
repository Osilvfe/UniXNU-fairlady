import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run194'
ANALYSIS = CURRENT / 'analysis'
FIXTURE = CURRENT / 'build/fairlady/gpu'


def main():
    source = (FIXTURE / 'GpuScanout.cpp').read_text()
    worker = 'namespace {\n' + source[source.index('struct ScanoutJob {'):]
    marker = 'static uint64_t ticks()\n'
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
    for mode in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11):
        result = subprocess.run([str(target), str(mode)], capture_output=True, text=True)
        (ANALYSIS / ('scanout-worker-' + str(mode) + '.log')).write_text(result.stdout + result.stderr)
        if result.returncode:
            print(result.stdout + result.stderr)
            result.check_returncode()
        outputs.append(result.stdout)
    report = dict(actual_worker_source_tested=True, gpu_worker_api_mocks_not_hardware=True,
        asan_ubsan_passed=True, multiple_bands_and_64_frame_trial_passed=True,
        callback_only_after_complete_fence_readback_unmap_unpin=True,
        unknown_dma_and_failed_cleanup_hold_original_swap_descriptors_and_display=True,
        source_prepare_cacheability_short_segment_verify_and_cleanup_failures_tested=True,
        original_panic_bounded_private_fence_only_quiesce_tested=True,
        no_gpu_mmio_or_reset_from_panic=True, command=compile_command, stdout=outputs, hardware_tested=False)
    (ANALYSIS / 'scanout-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(''.join(outputs), end='', flush=True)


if __name__ == '__main__':
    main()
