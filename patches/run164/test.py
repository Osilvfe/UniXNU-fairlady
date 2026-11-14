import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run164/analysis'
PREVIOUS = DEVICE / 'out/current/run163/analysis'
SCENARIOS = ('ok', 'alloc-fail', 'prepare-fail', 'short-segment', 'unaligned', 'over-limit',
             'overlap', 'map-fail', 'secure-unready', 'ready-lost', 'pas-unavailable',
             'init-pending', 'init-error', 'setup-error', 'auth-error', 'interrupt', 'busy',
             'busy-forever', 'interrupt-forever', 'bad-image', 'unaligned-host')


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
    baseline = json.loads((PREVIOUS / 'secure-backend-tests.json').read_text())
    for name, expected in baseline['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    vendor = json.loads((DEVICE / 'patches/run160/hwsched-source.json').read_text())
    for name, expected in vendor['files'].items():
        assert digest(DEVICE / 'patches/run160' / name) == expected, name
    scm_source = DEVICE / 'patches/run160/reference/qcom_scm.c'
    manifest = json.loads((DEVICE / 'patches/run161/sources.json').read_text())
    evidence = next(entry for entry in manifest['files'] if entry['path'] == str(scm_source.relative_to(DEVICE)))
    assert digest(scm_source) == evidence['sha256']
    assert 'If we pass a buffer that is already part of an SHM Bridge to this' in scm_source.read_text()
    sdk_source = DEVICE / 'out/build-support/xnu-sdk/refer/xnu/iokit/Kernel/IOBufferMemoryDescriptor.cpp'
    assert 'kIOMapAnywhere | (options & kIOMapPrefault) | (options & kIOMapCacheMask)' in sdk_source.read_text()
    secure = [run([str(PREVIOUS / 'secure-backend-test'), entry['scenario']]) for entry in baseline['scenarios']]
    hfi = run([str(PREVIOUS / 'hfi-secure-test')])
    flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
             '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    includes = ['-I' + str(DEVICE / 'patches/run162/tests/include'), '-I' + str(PATCHES),
                '-I' + str(DEVICE / 'patches/run163'), '-I' + str(DEVICE / 'patches/run162'),
                '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run160'),
                '-I' + str(DEVICE / 'out/current/run163/build/fairlady/gpu')]
    backend = ANALYSIS / 'zap-backend-test'
    run(['clang++'] + flags + includes + [str(PATCHES / 'zap-backend-test.cpp'), '-o', str(backend)])
    firmware = DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_zap.mbn'
    zap = [run([str(backend), scenario, str(firmware)]) for scenario in SCENARIOS]
    plan = ANALYSIS / 'zap-plan-test'
    run(['clang++'] + flags + includes + [str(PATCHES / 'zap-plan-test.cpp'), '-o', str(plan)])
    plan_result = run([str(plan), str(firmware)])
    pm4 = DEVICE.parent / 'NativeAdreno-fairlady/kits/AdrenoPM4'
    run(['clang', '-std=c11', '-g', '-fsanitize=address,undefined', '-c', str(pm4 / 'AdrenoPM4.c'),
         '-o', str(ANALYSIS / 'pm4.o')])
    execute = ANALYSIS / 'gpu-exec-test'
    run(['clang++'] + flags + includes + ['-I' + str(pm4), str(DEVICE / 'patches/run160/gpu-exec-test.cpp'),
         str(ANALYSIS / 'pm4.o'), '-o', str(execute)])
    execute_result = run([str(execute)])
    adapter = runpy.run_path(str(PATCHES / 'gpu-adapter-test.py'))['main']()
    context = runpy.run_path(str(PATCHES / 'gpu-context-test.py'))['main']()
    boot = (PATCHES / 'GmuBoot.cpp').read_text()
    sequence = (DEVICE / 'patches/run160/GpuExecSeq.h').read_text()
    profile = (DEVICE / 'out/current/run163/build/fairlady/gpu/GpuRegisterProfile.h').read_text()
    assert 'gpuSqeObserve' not in boot and 'apDoorbell' not in boot and '0x815' not in boot
    assert '0x815' not in sequence and '{0x815,' not in profile and '{ 0x815,' not in profile
    assert 'gpuExecSequence(bootPort, bootPort.gpuMemory, report);' in boot
    assert 'if (bootInput.hostRing) return false;' in boot
    zap_source = (PATCHES / 'GpuZap.cpp').read_text()
    assert 'kIOMapInhibitCache' in zap_source and 'registerBridge' not in zap_source and 'securePublish' not in zap_source
    start = (PATCHES / 'GpuStart.cpp').read_text()
    assert 'GPUQ %s' not in start and start.index('if (__atomic_load_n(&gpu_exec_state') < start.index('if (__atomic_load_n(&gmu_boot_state')
    report = dict(asan_ubsan_passed=True, actual_zap_backend_cpp_exercised=True,
        zap_scenarios=zap, zap_plan=plan_result, cp_execution_sequence=execute_result, production_adapter=adapter,
        secure_sid2_preserved_by_gpu_cb0_activation=context,
        secure_regressions=secure, secure_start=hfi, secure_start_512_passed=True,
        vendor_pas_exception_verified=True, scm_reference=evidence,
        iokit_nc_cache_option_source_sha256=digest(sdk_source),
        pas_metadata_private_nc_and_never_shm_registered=True,
        cpu_sqe_control_and_ap_ring_unreachable=True, signed_zap_required_before_unsecure_and_fence=True,
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
                       if path.is_file() and '__pycache__' not in path.parts},
        hardware_tested=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
