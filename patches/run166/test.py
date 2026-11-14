import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run166/analysis'
PREVIOUS = DEVICE / 'out/current/run165'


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
    previous = json.loads((PREVIOUS / 'analysis/cp-tests.json').read_text())
    for name, expected in previous['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    dtb = DEVICE.parent / 'files/fairlady/fairlady.dtb'
    assert digest(dtb) == '253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b'
    properties = subprocess.check_output(['fdtget', '-p', str(dtb), '/soc/kgsl-smmu@3da0000'], text=True)
    assert 'qcom,use-3-lvl-tables' in properties.splitlines()
    reference = DEVICE / 'patches/run161/reference/arm-smmu.c'
    assert digest(reference) == 'e73488bfdbf34213a4527952023c293f0541c68ac788397481e6d3ac5f93f3ae'
    vendor = reference.read_text()
    assert '{ ARM_SMMU_OPT_3LVL_TABLES, "qcom,use-3-lvl-tables" }' in vendor
    assert 'if (smmu->options & ARM_SMMU_OPT_3LVL_TABLES)\n\t\t\t\tias = min(ias, 39UL);' in vendor
    memory = (PREVIOUS / 'build/fairlady/gpu/GmuMemory.cpp').read_text()
    secure = (PREVIOUS / 'build/fairlady/gpu/GpuSecureMemory.cpp').read_text()
    for required in ('gpuInputBits = gmuGpuInputBits(report->translation.id2)',
                     'gpuTables, &gpuTableResult, true, gpuInputBits)',
                     'gpuTables, &gpuTableResult, false, gpuInputBits)',
                     'config = {gpuInputBits, 36, gpuTablePhysical',
                     'gpuInputBits != gmuGpuInputBits(smmu.read32(0x28))',
                     'ArmSmmu4KConfig config = {32, 36, report->tablePhysical'):
        assert required in memory, required
    assert 'backend.config = {gmuGpuInputBits(backend.smmu.read32(0x28))' in secure
    flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
             '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    includes = ['-I' + str(DEVICE / 'patches/run162/tests/include'), '-I' + str(PATCHES),
                '-I' + str(DEVICE / 'patches/run165'), '-I' + str(DEVICE / 'patches/run163'),
                '-I' + str(DEVICE / 'patches/run162'), '-I' + str(DEVICE / 'patches/run161'),
                '-I' + str(PREVIOUS / 'build/fairlady/gpu'), '-I' + str(DEVICE / 'patches/run160'),
                '-I' + str(DEVICE / 'patches/run107')]
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        output = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11', '-g', '-fsanitize=address,undefined', '-c',
             str(DEVICE / 'patches/run160/arm-smmu' / (name + '.c')), '-o', str(output)])
        objects.append(str(output))
    method = runpy.run_path(str(DEVICE / 'patches/run165/gpu-adapter-test.py'))['method']
    old_header = (PREVIOUS / 'build/fairlady/gpu/GmuMemoryAccess.h').read_text()
    old_helper = method(old_header, 'static inline unsigned gmuGpuInputBits(').replace('gmuGpuInputBits', 'oldGpuInputBits')
    fixture = '#include "GmuMemoryAccess.h"\n'
    fixture += (DEVICE / 'patches/run160/gmu-memory-test.cpp').read_text().split('int main(', 1)[0]
    fixture += old_helper + '\n' + (PATCHES / 'geometry-test.cpp').read_text()
    source = ANALYSIS / 'actual-geometry.cpp'
    source.write_text(fixture)
    geometry = ANALYSIS / 'actual-geometry'
    run(['clang++'] + flags + includes + [str(source)] + objects + ['-o', str(geometry)])
    geometry_result = run([str(geometry)])
    backend = ANALYSIS / 'secure-backend-test'
    run(['clang++'] + flags + includes + [str(PATCHES / 'secure-backend-test.cpp')] + objects + ['-o', str(backend)])
    scenarios = runpy.run_path(str(DEVICE / 'patches/run163/test.py'))['SCENARIOS']
    secure_results = [run([str(backend), scenario]) for scenario in scenarios]
    hfi = run(previous['secure_start']['command'])
    adapter_result = run([str(PREVIOUS / 'analysis/gpu-adapter/actual-adapter')])
    zap = [run(entry['command']) for entry in previous['zap_scenarios']]
    plan = run(previous['zap_plan']['command'])
    cp = run(previous['cp_execution_sequence']['command'])
    kernel = runpy.run_path(str(PATCHES / 'compile.py'))['main']()
    report = dict(asan_ubsan_passed=True, actual_zap_backend_cpp_exercised=True,
        zap_scenarios=zap, secure_regressions=secure_results, secure_start=hfi, secure_start_512_passed=True,
        actual_adapter=previous['actual_adapter'], frozen_adapter_rerun=adapter_result,
        zap_plan=plan, cp_execution_sequence=cp, actual_xnu_compile=kernel,
        vendor_pas_exception_verified=True, trusted_csw_pages_and_unmapped_tail_verified=True,
        old_four_level_configuration_reproduced=True, all_six_widths_clamped_and_exercised=True,
        shared_production_derivation_verified=True, gmu32_unchanged=True, geometry=geometry_result,
        geometry_fixture_sha256=digest(source), dtb_sha256=digest(dtb),
        reference=dict(path=str(reference.relative_to(DEVICE)), sha256=digest(reference),
                       revision='fc30e54174d254ff7f33622a9278e4435f6718d2'),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
                       if path.is_file() and '__pycache__' not in path.parts
                       and path.suffix in ('.cpp', '.h', '.py', '.patch')},
        hardware_tested=False, crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
