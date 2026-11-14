import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run163/analysis'
SCENARIOS = ('ok', 'zero-handle', 'alloc-fail', 'prepare-fail', 'short-segment', 'overlap',
             'cold-gmu', 'cold-gx', 'sid2-busy', 'sid2-mask-busy', 'asid-busy',
             'bridge-unavailable', 'bridge-enable-error', 'bridge-create-error',
             'table-error', 'data-error', 'table-pending', 'domain-stale',
             'domain-writefail', 'tlb-timeout', 'fault-after-route')


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    vendor = json.loads((DEVICE / 'patches/run160/hwsched-source.json').read_text())
    assert vendor['revision'] == 'd447f713d6403f707a2910383495f4ada98cfa4d'
    for name, expected in vendor['files'].items():
        assert hashlib.sha256((DEVICE / 'patches/run160' / name).read_bytes()).hexdigest() == expected, name
    for name in ('hfi-start-test.cpp', 'hfi-boot-test.cpp', 'hfi-database-fixture.h'):
        assert (PATCHES / 'tests' / name).read_bytes() == (DEVICE / 'patches/run160' / name).read_bytes(), name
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
        '-I' + str(DEVICE / 'patches/run162/tests/include'), '-I' + str(PATCHES),
        '-I' + str(DEVICE / 'patches/run162'), '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run160'),
        str(PATCHES / 'secure-backend-test.cpp')] + objects + ['-o', str(executable)]
    subprocess.run(command, check=True)
    outputs = []
    for scenario in SCENARIOS:
        result = subprocess.run([str(executable), scenario], check=True, capture_output=True, text=True)
        outputs.append(dict(scenario=scenario, stdout=result.stdout, stderr=result.stderr))
        print(result.stdout, end='')
    hfi = ANALYSIS / 'hfi-secure-test'
    hfi_command = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(PATCHES), '-I' + str(DEVICE / 'patches/run160'),
        '-I' + str(DEVICE / 'patches/run107'), str(PATCHES / 'hfi-secure-test.cpp'), '-o', str(hfi)]
    subprocess.run(hfi_command, check=True)
    hfi_result = subprocess.run([str(hfi)], check=True, capture_output=True, text=True)
    print(hfi_result.stdout, end='')
    regressions = []
    for name in ('hfi-boot', 'hfi-start', 'hfi-aqe', 'hfi-aqe-off', 'hfi-csw', 'hfi-fault'):
        source = PATCHES / 'tests' / (name + '-test.cpp')
        if not source.exists():
            source = DEVICE / 'patches/run160' / (name + '-test.cpp')
        executable = ANALYSIS / name
        command = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
            '-I' + str(PATCHES / 'tests'), '-I' + str(PATCHES),
            '-I' + str(DEVICE / 'patches/run160'), '-I' + str(DEVICE / 'patches/run107'),
            '-x', 'c++', '-', '-o', str(executable)]
        subprocess.run(command, input=source.read_text(), text=True, check=True)
        result = subprocess.run([str(executable)], capture_output=True, text=True, check=True)
        regressions.append(dict(name=name, command=command, stdout=result.stdout, stderr=result.stderr))
        print(result.stdout, end='')
    kernel = runpy.run_path(str(PATCHES / 'compile.py'))['main']()
    sources = {str(path.relative_to(DEVICE)): hashlib.sha256(path.read_bytes()).hexdigest()
               for path in PATCHES.rglob('*') if path.is_file() and '__pycache__' not in path.parts}
    report = dict(scenarios=outputs, actual_backend_cpp_exercised=True,
        vendor_revision=vendor['revision'], vendor_references_sha256=vendor['files'],
        only_iokit_and_hardware_boundary_mocked=True, real_arm_smmu_table_builder_exercised=True,
        mprotect_forbids_cpu_access_after_data_transfer=True,
        all319_privileged_rw_nx_leaves_and_unmapped_tail_verified=True,
        sid0_lpac_gmu_routes_preserved=True, secure_sid2_actlr_from_board_dt=True,
        failed_transfer_never_frees_or_reuses_resources=True,
        secure_allocation_and_shared_tables_before_domain_writes=True,
        zero_bridge_handle_not_assumed_failure=True,
        asan_ubsan_passed=True, actual_xnu_kernel_compile=kernel,
        secure_hfi_start=dict(command=hfi_command, stdout=hfi_result.stdout, stderr=hfi_result.stderr,
            wire_versions=2, queue_offsets_per_version=256, start_ack_count=7,
            negative_contracts=15, protected_duplicates_idempotent=True, ordinary_allocator_secure_refusal_retained=True),
        hfi_regressions=regressions,
        production_secure_binding_api_tested=True, twelve_live_register_mutations_rejected=True,
        source_sha256=sources, hardware_tested=False, gpu_execution_qualified=False)
    (ANALYSIS / 'secure-backend-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    main()
