import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess

DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
PREVIOUS = DEVICE / 'out/current/run169'
ANALYSIS = DEVICE / 'out/current/run170/analysis'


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
    baseline = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    for name, expected in baseline['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    shutil.copytree(PREVIOUS / 'build/fairlady/gpu', fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.iterdir():
        if path.suffix in ('.h', '.cpp') and not path.name.endswith('-test.cpp'):
            shutil.copy2(path, fixture / path.name)
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    includes = ['-I' + str(fixture), '-I' + str(DEVICE / 'patches/run162/tests/include'),
                '-I' + str(DEVICE / 'patches/run163/tests'), '-I' + str(DEVICE / 'patches/run163'),
                '-I' + str(DEVICE / 'patches/run162'), '-I' + str(DEVICE / 'patches/run161'),
                '-I' + str(DEVICE / 'patches/run107')]
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + includes
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        target = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'arm-smmu' / (name + '.c')), '-o', str(target)])
        objects.append(str(target))
    host = ANALYSIS / 'host-test'
    run(cpp + [str(PATCHES / 'host-test.cpp'), '-o', str(host)])
    host_test = run([str(host)])
    backend = ANALYSIS / 'secure-backend-test'
    run(cpp + [str(PATCHES / 'secure-backend-test.cpp')] + objects + ['-o', str(backend)])
    scenarios = list(runpy.run_path(str(DEVICE / 'patches/run163/test.py'))['SCENARIOS'])
    scenarios += ['tbu-map-fail', 'tbu-halt-timeout', 'tbu-resume-fail', 'probe-alias',
                  'probe-timeout', 'probe-fault', 'probe-global', 'probe-cold-lost',
                  'tbu-busy', 'tbu-unreadable', 'probe-route-stale', 'probe-prefault']
    secure = [run([str(backend), scenario]) for scenario in scenarios]
    memory = runpy.run_path(str(PATCHES / 'memory-test.py'))['main'](fixture, cpp, objects)
    publication = runpy.run_path(str(PATCHES / 'publication-test.py'))['main']()
    assembly_source = ANALYSIS / 'host-platform.cpp'
    assembly_source.write_text('#include "GpuHostPlatform.h"\nextern "C" uint64_t probe(uintptr_t address) { return gpuHostTranslation(address); }\n')
    assembly = ANALYSIS / 'host-platform.s'
    run(['clang++', '--target=aarch64-none-elf', '-O2', '-S', '-I' + str(fixture), str(assembly_source), '-o', str(assembly)])
    encoded = assembly.read_text().lower()
    assert 's1e1r' in encoded and 'daifset' in encoded and 'par_el1' in encoded and 'daif,' in encoded
    prior = json.loads((PREVIOUS / 'analysis/cp-tests.json').read_text())
    frozen = {name: run(prior[name]['command']) for name in ('actual_fault_probe', 'actual_transfer_observer',
        'actual_async_fault_probe', 'actual_queue_work_regression', 'secure_start', 'zap_plan', 'cp_execution_sequence')}
    frozen_adapter = run([str(PREVIOUS / 'analysis/gpu-adapter/actual-adapter')])
    zap = [run(entry['command']) for entry in prior['zap_scenarios']]
    vendor = DEVICE / 'patches/run122/reference/oneplus-sm8850-arm-smmu-qcom.c'
    original = vendor.read_text()
    assert '#define QTB_OVR_ECATS_INFLD1_NON_SEC\tBIT(3)' in original
    assert 'if (!(trans_flags & IOMMU_TRANS_SEC))' in original
    assert 'QTB_OVR_ECATS_INFLD1_TR_TYPE_SHARED 4' in original
    report = dict(prior, asan_ubsan_passed=True, actual_host_par_decoder=host_test,
        actual_memory_host_gate=memory, actual_secure_probe_backend=True,
        cpu_probe_arm64_assembly_sha256=digest(assembly), secure_regressions=secure,
        secure_probe_scenarios=len(scenarios), secure_probe_all319_pages=True,
        protected_data_cpu_inaccessible_during_probe=True, secure_probe_no_smmu_route_or_context_writes=True,
        production_checkpoint_includes_host_and_secure_counts=True, immediate_fault_publication=publication,
        frozen_regressions=frozen, frozen_adapter_rerun=frozen_adapter, zap_scenarios=zap,
        prior_report_sha256=digest(PREVIOUS / 'analysis/cp-tests.json'),
        new_probe_is_not_dma_or_rendering_proof=True,
        qtb_reference=dict(path=str(vendor.relative_to(DEVICE)), sha256=digest(vendor)),
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
            if path.is_file() and '__pycache__' not in path.parts and path.suffix in ('.h', '.cpp', '.py', '.patch')},
        hardware_tested=False, crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
