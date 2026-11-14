import json
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run152/analysis'


def main():
    target = ANALYSIS / 'ap-ring-tests'
    (target / 'IOKit').mkdir(parents=True, exist_ok=True)
    for name in ('IOTypes.h', 'IOLib.h'):
        (target / 'IOKit' / name).touch()
    native = DEVICE.parent / 'NativeAdreno-fairlady'
    method = runpy.run_path(str(PATCHES / 'gpu-adapter-test.py'))['method']
    doorbell = method((PATCHES / 'GmuBoot.cpp').read_text(), 'bool apDoorbell(')
    fixture = '#include "GmuBootSeq.h"\n' + (PATCHES / 'gpu-ap-test.cpp').read_text().replace('AP_DOORBELL_METHOD', doorbell)
    source = target / 'actual-ap-ring.cpp'
    source.write_text(fixture)
    flags = ['-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    pm4 = target / 'pm4.o'
    subprocess.run(['clang', '-std=c11', *flags, '-c', str(native / 'kits/AdrenoPM4/AdrenoPM4.c'), '-o', str(pm4)], check=True)
    binary = target / 'actual-ap-ring'
    subprocess.run(['clang++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                    '-include', str(native / 'tests/XnuMemoryFixture.h'),
                    '-I' + str(target), '-I' + str(native), '-I' + str(native / 'kits/AdrenoPM4'),
                    '-I' + str(PATCHES), str(source), str(native / 'NativeAdrenoRing.cpp'),
                    str(pm4), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
    hfi = target / 'hfi-ap'
    subprocess.run(['clang++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                    '-I' + str(PATCHES), str(PATCHES / 'hfi-ap-test.cpp'), '-o', str(hfi)], check=True)
    subprocess.run([str(hfi)], check=True)
    report = dict(actual_native_ring_and_production_doorbell_exercised=True,
                  ap_four_ack_all256_offsets_exercised=True,
                  ap_three_fences_and_separate_gpu_sentinel_exercised=True,
                  no_pending_gx_reads_and_uncertain_resources_retained=True,
                  secure_and_mixed_profile_refusal_exercised=True,
                  cb0_and_fresh_rptr_wptr_and_register_image_before_sqe_exercised=True,
                  sqe_enable_after_first_cp_publication_before_wptr_exercised=True,
                  no_gx_read_or_checkpoint_between_sqe_and_wptr_exercised=True,
                  asan_ubsan_passed=True, hardware_tested=False)
    (ANALYSIS / 'ap-ring-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
