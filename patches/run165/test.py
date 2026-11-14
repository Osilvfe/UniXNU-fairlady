import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run165/analysis'
PREVIOUS = DEVICE / 'out/current/run164/analysis'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True)
    if result.returncode:
        print(result.stdout + result.stderr)
        result.check_returncode()
    print(result.stdout, end='')
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def main():
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    previous = json.loads((PREVIOUS / 'cp-tests.json').read_text())
    for name, expected in previous['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    native = (PATCHES / 'reference/kgsl_iommu.h').read_text().replace('\\\n', '')
    assert '#define KGSL_IOMMU_SECURE_BASE64\t0x100000000ULL' in native
    assert '#define KGSL_IOMMU_SECURE_SIZE32 SZ_256M' in native
    assert '(KGSL_IOMMU_SECURE_BASE64 - KGSL_IOMMU_SECURE_SIZE32)' in native
    old_profile = (DEVICE / 'out/current/run164/build/fairlady/gpu/GpuRegisterProfile.h').read_text()
    registers = {int(word, 16): int(value, 16) for word, value in
                 re.findall(r'\{(0xf80[0-3]), (0x[0-9a-f]+), 0\}', old_profile)}
    base = registers[0xf800] | (registers[0xf801] << 32)
    end = base + registers[0xf802]
    assert base == 0xf0000000 and end == 0x100000000 and registers[0xf803] == 0
    assert not (base <= 0x100000000 and 0x13f000 <= end - 0x100000000)
    flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
             '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    includes = ['-I' + str(DEVICE / 'patches/run162/tests/include'), '-I' + str(PATCHES),
                '-I' + str(DEVICE / 'patches/run163'), '-I' + str(DEVICE / 'patches/run162'),
                '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run160'),
                '-I' + str(DEVICE / 'patches/run107'),
                '-I' + str(DEVICE / 'out/current/run164/build/fairlady/gpu')]
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        output = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11', '-g', '-fsanitize=address,undefined', '-c',
             str(DEVICE / 'patches/run160/arm-smmu' / (name + '.c')), '-o', str(output)])
        objects.append(str(output))
    backend = ANALYSIS / 'secure-backend-test'
    run(['clang++'] + flags + includes + [str(PATCHES / 'secure-backend-test.cpp')] + objects + ['-o', str(backend)])
    scenarios = runpy.run_path(str(DEVICE / 'patches/run163/test.py'))['SCENARIOS']
    secure = [run([str(backend), scenario]) for scenario in scenarios]
    hfi = ANALYSIS / 'hfi-secure-test'
    run(['clang++'] + flags + includes + [str(PATCHES / 'hfi-secure-test.cpp'), '-o', str(hfi)])
    hfi_result = run([str(hfi)])
    adapter = runpy.run_path(str(PATCHES / 'gpu-adapter-test.py'))['main']()
    zap = [run(entry['command']) for entry in previous['zap_scenarios']]
    plan = run(previous['zap_plan']['command'])
    cp = run(previous['cp_execution_sequence']['command'])
    kernel = runpy.run_path(str(PATCHES / 'compile.py'))['main']()
    report = dict(asan_ubsan_passed=True, actual_zap_backend_cpp_exercised=True,
        zap_scenarios=zap, secure_regressions=secure, secure_start=hfi_result, secure_start_512_passed=True,
        actual_adapter=adapter, zap_plan=plan, cp_execution_sequence=cp, actual_xnu_compile=kernel,
        vendor_pas_exception_verified=True, old_csw_outside_configured_tsb_reproduced=True,
        old_config=dict(csw_address=0x100000000, trusted_base=base, trusted_end_exclusive=end,
                        trusted_bytes=registers[0xf802], unchanged_in_new_profile=True),
        new_config=dict(csw_address=base, csw_bytes=0x13f000, physical_ownership_unchanged=True),
        trusted_csw_pages_and_unmapped_tail_verified=True,
        firmware_address_fields_remain_64bit=True, trusted_window_not_expanded=True,
        reference=dict(repository='https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850',
                       revision='d447f713d6403f707a2910383495f4ada98cfa4d',
                       files={path.name: digest(path) for path in (PATCHES / 'reference').iterdir()}),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
                       if path.is_file() and '__pycache__' not in path.parts},
        hardware_tested=False, crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
