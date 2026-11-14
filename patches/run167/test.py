import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
PREVIOUS = DEVICE / 'out/current/run166'
ANALYSIS = DEVICE / 'out/current/run167/analysis'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True)
    if result.returncode:
        print(result.stdout + result.stderr)
        result.check_returncode()
    print(result.stdout, end='', flush=True)
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def main():
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    fixture = ANALYSIS / 'fixture'
    fixture.mkdir(exist_ok=True)
    baseline = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    for name, expected in baseline['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    gpu = PREVIOUS / 'build/fairlady/gpu'
    shutil.copytree(gpu, fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.iterdir():
        if path.suffix in ('.h', '.cpp') and not path.name.endswith('-test.cpp'):
            shutil.copy2(path, fixture / path.name)
    method = runpy.run_path(str(DEVICE / 'patches/run165/gpu-adapter-test.py'))['method']
    model = (DEVICE / 'patches/run160/gmu-memory-test.cpp').read_text().split('int main(', 1)[0]
    model = model.replace('struct Model {', 'struct Tbu : std::vector<uint64_t> { uintptr_t base = 1; Tbu() : std::vector<uint64_t>(512) {} };\nstruct Model {\n    uintptr_t base = 1; bool corruptUpper = false;')
    model = model.replace('std::vector<uint64_t> tbu = std::vector<uint64_t>(0x1000 / 8);', 'Tbu tbu;')
    model = model.replace('return registers.at(offset / 8); }', 'return registers.at(offset / 8) ^ (corruptUpper && offset == 0x20028 ? 4096U : 0U); }')
    model = model.replace('uint64_t table = registers.at((context + 0x20) / 8)',
                          'const bool upper = (value >> 48) != 0;\n        const uint32_t tcr = read32(context + 0x30);\n        if (tcr & (1U << (upper ? 23 : 7))) return 1;\n        uint64_t table = registers.at((context + (upper ? 0x28 : 0x20)) / 8)')
    model = model.replace('const unsigned inputBits = 64 - (read32(context + 0x30) & 63U);',
                          'const unsigned inputBits = 64 - ((tcr >> (upper ? 16 : 0)) & 63U);\n        if (table == tablePhysical + sizeof(tableData) + 4096) return 1;')
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
    extracted = method(memory, 'struct ServiceBacking') + ';\n'
    for marker in ('int FairladyGmuAllocate(', 'static bool gpuOwnBuffer(',
                   'bool FairladyGpuPrepareMemory(', 'bool FairladyGpuActivateMemory('):
        extracted += method(memory, marker) + '\n'
    source = ANALYSIS / 'actual-memory.cpp'
    source.write_text(model + (PATCHES / 'memory-test.cpp').read_text().replace('@@METHODS@@', extracted))
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    includes = ['-I' + str(fixture), '-I' + str(DEVICE / 'patches/run162/tests/include'),
                '-I' + str(DEVICE / 'patches/run163'), '-I' + str(DEVICE / 'patches/run162'),
                '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run107')]
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        target = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'arm-smmu' / (name + '.c')), '-o', str(target)])
        objects.append(str(target))
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + includes
    target = ANALYSIS / 'actual-memory'
    run(cpp + [str(source)] + objects + ['-o', str(target)])
    firmware = DEVICE / 'out/inputs/gpu-firmware/21H461'
    actual = run([str(target), str(firmware / 'gen80200_sqe.fw'), str(firmware / 'gen80200_aqe.fw')])
    hfi = ANALYSIS / 'hfi-secure-test'
    run(cpp + [str(PATCHES / 'hfi-secure-test.cpp'), '-o', str(hfi)])
    hfi_result = run([str(hfi)])
    backend = ANALYSIS / 'secure-backend-test'
    secure_source = ANALYSIS / 'secure-backend-test.cpp'
    secure_source.write_bytes((DEVICE / 'patches/run166/secure-backend-test.cpp').read_bytes())
    run(cpp + [str(secure_source)] + objects + ['-o', str(backend)])
    scenarios = runpy.run_path(str(DEVICE / 'patches/run163/test.py'))['SCENARIOS']
    secure = [run([str(backend), scenario]) for scenario in scenarios]
    pm4 = DEVICE.parent / 'NativeAdreno-fairlady/kits/AdrenoPM4'
    pm4_object = ANALYSIS / 'pm4.o'
    run(['clang', '-std=c11'] + flags + ['-c', str(pm4 / 'AdrenoPM4.c'), '-o', str(pm4_object)])
    execution = ANALYSIS / 'gpu-exec-test'
    run(cpp + ['-I' + str(pm4), str(PATCHES / 'gpu-exec-test.cpp'), str(pm4_object), '-o', str(execution)])
    cp = run([str(execution)])
    old = json.loads((PREVIOUS / 'analysis/cp-tests.json').read_text())
    adapter = run(old['frozen_adapter_rerun']['command'])
    zap = [run(entry['command']) for entry in old['zap_scenarios']]
    plan = run(old['zap_plan']['command'])
    references = {}
    for path in (DEVICE / 'patches/run160/reference/kgsl_iommu.c',
                 DEVICE / 'patches/run160/reference/oneplus-sm8850-arm-smmu-qcom.c'):
        references[str(path.relative_to(DEVICE))] = digest(path)
    vendor = (DEVICE / 'patches/run160/reference/kgsl_iommu.c').read_text()
    assert '#define KGSL_IOMMU_SPLIT_TABLE_BASE 0x0001ff8000000000ULL' in vendor
    assert 'iommu_pt->base.global_base = KGSL_IOMMU_SPLIT_TABLE_BASE;' in vendor
    assert 'gpuaddr |= 0xffff000000000000;' in vendor
    report = dict(asan_ubsan_passed=True, actual_memory_prepare_and_activation=actual,
        actual_allocator_firmware_copy_upper_tables_context_and_ecats_exercised=True,
        no_low_gpu_global_aliases=True, actual_empty_lower_root=True,
        prior_gpu_address_dependency_on_physical_offset_reproduced=True,
        defensive_gpu_virtual_alignment_4k_through_2m_verified=True,
        upper_globals_survive_lower_root_replacement_model=True,
        high_address_hfi_start_512=hfi_result, secure_start_512_passed=True,
        secure_regressions=secure, high_address_cp_sequence=cp,
        frozen_adapter_rerun=adapter, zap_scenarios=zap, zap_plan=plan,
        references_sha256=references, generated_fixture_sha256=digest(source),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
            if path.is_file() and '__pycache__' not in path.parts
            and path.suffix in ('.py', '.cpp', '.h', '.patch')},
        hardware_tested=False, crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
