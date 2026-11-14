import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[1]
RELEASE = DEVICE / 'out/current/run169'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def execute(arguments):
    executable = Path(arguments[0]).resolve()
    if not executable.is_relative_to(DEVICE / 'out') or not executable.is_file():
        raise ValueError('Only the existing local regression executables may be run')
    result = subprocess.run(arguments, cwd=DEVICE, text=True, capture_output=True, check=True,
                            timeout=120, env={**os.environ, 'TMPDIR': str(DEVICE / 'out')})
    return dict(command=arguments, executable_sha256=digest(executable),
                stdout=result.stdout, stderr=result.stderr, exit_status=result.returncode)


def review():
    build = json.loads((RELEASE / 'analysis/source-build.json').read_text())
    for name, expected in build['source_sha256'].items():
        if digest(DEVICE / name) != expected:
            raise ValueError('Published source changed: ' + name)
    immutable = {
        'artifacts/current/run169/UniXNU-fairlady-run169-async-fault-boot.img':
            '79e3334976b057d1d54fa2170555be2c4dac360f46a1f5d6afba1b5378758b64',
        'out/current/run169/analysis/source-snapshot.tar.gz':
            '8adb88c8961cd1a5b85c7ccacdaaf937be4b013058ae680822c7952e6e6ddb9d',
    }
    for name, expected in immutable.items():
        if digest(DEVICE / name) != expected:
            raise ValueError('Published artifact changed: ' + name)
    baseline = json.loads((RELEASE / 'analysis/cp-tests.json').read_text())
    regressions = {name: execute(baseline[name]['command']) for name in (
        'actual_fault_probe', 'actual_transfer_observer', 'actual_async_fault_probe',
        'append_only_report_layout', 'actual_queue_work_regression', 'frozen_memory_regression',
        'secure_start', 'zap_plan', 'cp_execution_sequence')}
    for name, path in (
            ('immediate_fault_publication', RELEASE / 'analysis/publication-test'),
            ('production_adapter', RELEASE / 'analysis/gpu-adapter/actual-adapter')):
        regressions[name] = execute([str(path)])
    for name in ('secure_regressions', 'zap_scenarios'):
        for index, entry in enumerate(baseline[name]):
            regressions[name + '-' + str(index)] = execute(entry['command'])
    spec = importlib.util.spec_from_file_location(
        'raw_bootstrap', Path(__file__).with_name('audit-fairlady-gmu-raw-bootstrap.py'))
    bootstrap = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bootstrap)
    image = (DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin').read_bytes()
    references = [DEVICE / 'patches/run160/reference' / name for name in (
        'adreno-gpulist.h', 'adreno_gen8.c', 'adreno_gen8_hwsched.c',
        'adreno_gen8_hwsched_hfi.c', 'adreno_hfi.h', 'kgsl_iommu.c', 'qcom_scm.c')]
    references += [DEVICE / 'patches/run161/reference/arm-smmu.c',
                   DEVICE / 'patches/run168/reference/kgsl_regmap.c']
    references += [DEVICE / 'out/build-support/xnu-sdk/.cache/xnu-work/iokit/Kernel' / name
                   for name in ('IOBufferMemoryDescriptor.cpp', 'IOMemoryDescriptor.cpp')]
    review_sources = [Path(__file__), Path(__file__).with_name('audit-fairlady-gmu-raw-bootstrap.py'),
                      Path(__file__).with_name('test-fairlady-gmu-raw-bootstrap.py')]
    return dict(
        run169_outcome=json.loads((DEVICE / 'patches/run169/hardware-20261106-1640.json').read_text()),
        immutable_release=immutable, published_source_files_checked=len(build['source_sha256']),
        existing_frozen_regression_executables=regressions,
        regression_invocations=len(regressions),
        consulted_reference_sha256={str(path.relative_to(DEVICE)): digest(path) for path in references},
        review_source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in review_sources},
        new_firmware_instruction_experiment=bootstrap.audit(image),
        scope='Source/hash review, rerun frozen host executables, and one new bounded firmware-instruction experiment',
        unresolved=[
            'No faulting PC or completed RAW/CP evidence from Run169',
            'SID0/5 ECATS is not proof of real CP instruction or DDR access',
            'SID2 readiness verifies ownership calls and register bindings, not secure ECATS or secure DMA',
            'hostUncached records the allocation request, not a live CPU translation-attribute observation',
            'Requested GX frequency and RSC completion do not measure live GX/NoC/XPU access',
            'A830 AP-ring success does not qualify an A840v2 AP route or enable optional HWSCHED features',
        ],
        production_sources_modified=False, new_boot_built=False, phone_operated=False,
        crash_root_cause_proven=False, gpu_execution_qualified=False)


def main():
    parser = argparse.ArgumentParser(description='Reproduce the offline Run169 review without rewriting its release')
    parser.add_argument('--output', type=Path, required=True)
    arguments = parser.parse_args()
    if arguments.output.exists():
        raise FileExistsError(arguments.output)
    report = review()
    with arguments.output.open('x') as stream:
        stream.write(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(report=str(arguments.output), source_files=report['published_source_files_checked'],
                          regression_invocations=report['regression_invocations'],
                          firmware_fixtures=len(report['new_firmware_instruction_experiment']['fixtures']),
                          new_boot_built=False, crash_root_cause_proven=False)))


if __name__ == '__main__':
    main()
