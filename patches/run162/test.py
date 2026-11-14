import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run162/analysis'
SCENARIOS = ('ok', 'zero-handle', 'alloc-fail', 'prepare-fail', 'short-segment', 'overlap',
             'cold-gmu', 'cold-gx', 'sid2-busy', 'sid2-mask-busy', 'asid-busy',
             'bridge-unavailable', 'bridge-enable-error', 'bridge-create-error',
             'table-error', 'data-error', 'table-pending', 'domain-stale',
             'domain-writefail', 'tlb-timeout', 'fault-after-route')


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    runpy.run_path(str(DEVICE / 'patches/run161/test.py'))['main']()
    dtb = DEVICE.parent / 'files/fairlady/fairlady.dtb'
    assert hashlib.sha256(dtb.read_bytes()).hexdigest() == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
    words = subprocess.check_output(['fdtget', '-t', 'x', str(dtb), '/soc/kgsl-smmu@3da0000', 'qcom,actlr'], text=True)
    rows = [int(word, 16) for word in words.split()]
    assert [2, 0, 0x32b] in [rows[index:index + 3] for index in range(0, len(rows), 3)]
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        target = ANALYSIS / (name + '.o')
        subprocess.run(['clang', '-std=c11'] + flags + ['-c', str(DEVICE / 'patches/run160/arm-smmu' / (name + '.c')),
                        '-o', str(target)], check=True)
        objects.append(str(target))
    executable = ANALYSIS / 'secure-backend-test'
    command = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(PATCHES / 'tests/include'), '-I' + str(PATCHES),
        '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run160'),
        str(PATCHES / 'secure-backend-test.cpp')] + objects + ['-o', str(executable)]
    subprocess.run(command, check=True)
    outputs = []
    for scenario in SCENARIOS:
        result = subprocess.run([str(executable), scenario], check=True, capture_output=True, text=True)
        outputs.append(dict(scenario=scenario, stdout=result.stdout, stderr=result.stderr))
        print(result.stdout, end='')
    kernel = runpy.run_path(str(PATCHES / 'compile.py'))['main']()
    sources = {str(path.relative_to(DEVICE)): hashlib.sha256(path.read_bytes()).hexdigest()
               for path in PATCHES.rglob('*') if path.is_file() and '__pycache__' not in path.parts}
    report = dict(scenarios=outputs, actual_backend_cpp_exercised=True,
        only_iokit_and_hardware_boundary_mocked=True, real_arm_smmu_table_builder_exercised=True,
        mprotect_forbids_cpu_access_after_data_transfer=True,
        all319_privileged_rw_nx_leaves_and_unmapped_tail_verified=True,
        sid0_lpac_gmu_routes_preserved=True, secure_sid2_actlr_from_board_dt=True,
        failed_transfer_never_frees_or_reuses_resources=True,
        secure_allocation_and_shared_tables_before_domain_writes=True,
        zero_bridge_handle_not_assumed_failure=True,
        asan_ubsan_passed=True, actual_xnu_kernel_compile=kernel,
        source_sha256=sources, hardware_tested=False, gpu_execution_qualified=False)
    (ANALYSIS / 'secure-backend-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    main()
